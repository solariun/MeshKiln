// SPDX-License-Identifier: MIT
#include "Params.h"

#include <algorithm>
#include <cctype>

#include <cstdlib>

namespace mk {

namespace {
// Tags: "generate" is chosen per request, and the INI value is its default. "local" names a
// program, a folder or the network address, so it changes only from the server itself.
inix::Schema build() {
    inix::Schema s;
    s.title("MeshKiln");
    s.section("image", "Picture", "How the subject is lifted out of the picture before modelling.", "New models");
    s.section("shape", "Shape", "How much detail the model works out, and how closely it follows the picture.", "New models");
    s.section("mesh", "Surface", "Turning the raw result into a clean surface a slicer accepts.", "New models");
    s.section("parts", "Pieces", "Cuts the model into parts that are printed and painted apart, then snapped together.", "New models");
    s.section("print", "Print", "Size, position and base of the STL.", "New models");
    s.section("texture", "Color", "Optional colored copy (GLB). An STL never carries color.", "New models");
    s.section("queue", "Queue", "How requests from everyone on the network wait their turn.", "This server");
    s.section("engine", "Engine", "The program and weights that do the work.", "This server");
    s.section("draw", "Pictures from words", "The programs and models that draw a picture, or a new one from yours.", "This server");
    s.section("folders", "Folders", "Where results and unfinished work are kept.", "This server");
    s.section("access", "Access", "What people on the network may do.", "This server");
    s.section("view", "Page", "How the page looks and what the print estimate assumes.", "This server");
    s.section("server", "Server", "Network address and limits.", "This server");

    s.toggle("image.statue", true).label("Statue first").group("Statue")
        .effect("The 3D model is made straight from your picture.", "Your picture is drawn as a statue first, and you say if it looks good.")
        .help("Photos and drawings carry light and lines that a model cannot have. As a statue the form is clear, and you see it before the long wait. It is grey clay, or painted in the picture's colors when a colored copy is made. Skipped with several pictures.")
        .tag("generate");
    s.choice("image.turn", "off").label("Other sides").group("Statue")
        .option("off", "None", "The 3D step makes up the back by itself.")
        .option("back", "Back", "The back is drawn too. A cleaner back for twice the drawing time.")
        .option("all", "All sides", "Right, back and left are drawn too. Four times the drawing time.")
        .help("Draws the sides your picture does not show, and uses them for the 3D model. They are made up; you check them before the long wait. With two people close together, Back is safer: their sides often come out wrong. Only for Everyday.")
        .when("image.statue=on").when("shape.model=trellis").tag("generate");
    s.toggle("image.base", false).label("Stand on a base").group("Statue")
        .effect("The statue stands by itself.", "A flat round base is drawn under the statue.")
        .help("A base holds separate feet together and keeps a figure from tipping over. It is part of the statue; for a plate of exact size see Plate under the model.")
        .when("image.statue=on").tag("generate");
    s.choice("image.background", "auto").label("Background removal").group("Cut-out")
        .option("auto", "Automatic", "The neural cut-out, whatever the picture is like.", "M12 3l2 6 6 2-6 2-2 6-2-6-6-2 6-2z")
        .option("birefnet", "Neural cut-out", "A network finds the subject. Works on busy backgrounds.", "M4 4h4M4 4v4M20 4h-4M20 4v4M4 20h4M4 20v-4M20 20h-4M20 20v-4M12 7a2.500 2.500 0 1 0 .01 0M8 17a4 4 0 0 1 8 0")
        .option("threshold", "White background", "Removes white. Instant, but bright highlights can become holes.", "M4 4h16v16H4zM12 8a4 4 0 1 0 .01 0")
        .help("The first step for every picture: a network (BiRefNet) finds the subject and everything else goes. White background is instant but can punch holes in bright highlights.")
        .tag("generate");
    s.toggle("image.subject", true).label("Only the main subject").group("Cut-out")
        .effect("Everything the network finds: groups, things standing apart.", "The largest thing and what touches it; side figures and stray bits go.")
        .help("Keeps a model from being shared by several figures or pieces of the background. Turn it off for a scene or a pair.")
        .when("image.background!=threshold").tag("generate");
    s.real("image.blend", 2).label("View blending").group("Several pictures")
        .effect("Sides melt into each other.", "Each side follows its own picture more sharply; seams can show.").range(0.1, 10).step(0.1)
        .help("Only with several views: higher trusts each view more strictly for the side it faces.")
        .when("shape.model=trellis").tag("generate").advanced();
    s.real("image.yaw", 0).label("View angle offset").group("Several pictures").unit("\xC2\xB0").range(-180, 180).step(1)
        .help("Only with several views: added to every view's angle when the front picture is not straight on.")
        .when("shape.model=trellis").tag("generate").advanced();
    s.toggle("image.turns", true).label("Views take turns").group("Several pictures")
        .effect("With all four sides, front and back guide one step and the two sides the next: about a fifth less time at Detail 512, more at 1024.", "Every view guides every step: slower, and it looked the same.")
        .help("Only with all four views. Each step costs the graphics chip one pass for each view it uses.")
        .when("shape.model=trellis").tag("generate").advanced();
    s.choice("image.stages", "all").label("Views guide").group("Several pictures")
        .option("all", "Everything")
        .option("shape,tex", "Surface only")
        .option("ss,shape", "Shape only")
        .option("ss", "Rough form only")
        .help("Which steps use all the views; the others use the front one. Surface only: the pose comes from the front, so a back drawn in another pose adds an arm or a leg less often. Not never: look at the views first.")
        .when("shape.model=trellis").tag("generate").advanced();

    s.choice("shape.model", "trellis").label("Made by").group("Model")
        .option("trellis", "Everyday", "Most things. Clean faces.")
        .option("pixal3d", "Look-alike", "Can add odd parts. Check all sides.")
        .option("direct3d", "Sharpest", "Fur, armor, fine detail. Slowest.")
        .help("Which AI model makes the shape: TRELLIS.2 (Everyday), Pixal3D (Look-alike) or Direct3D-V3 (Sharpest). Sharpest uses the front picture only; Look-alike takes more sides where its files for that are installed.")
        .tag("generate");
    s.real("shape.fov", 20).label("Lens of the picture").group("Model")
        .effect("A picture from far away, as statues are drawn.", "A picture from close by with a wide lens. With the wrong lens the model leans and its underside is slanted.").unit("\xC2\xB0").range(10, 90).step(1)
        .help("Look-alike builds the shape through the camera that took the picture, so it has to be told how wide that camera saw. Statues drawn here look as if seen from far away: 20. A phone photo from close by is about 50 to 70.")
        .when("shape.model=pixal3d").tag("generate").advanced();
    s.choice("shape.resolution", "512").label("Detail").group("Quality")
        .option("512", "512", "One network. A few minutes on a recent graphics chip, about 10 on an M2.")
        .option("1024", "1024", "Finer surface, a second network, far longer.")
        .option("1536", "1536", "The finest. Meant for a strong graphics card.")
        .help("Voxel grid the surface is decoded on. 512 is the light path; 1024 and 1536 run a second network and need several times the time and memory.")
        .tag("generate");
    s.integer("shape.steps", 12).label("Steps").group("Quality")
        .effect("Faster, rougher. Below 8 parts can go missing.", "Cleaner shapes. Time grows in step with it; above 25 little is gained.").range(2, 50).step(1)
        .help("Sampling steps of each network. 12 is what the model was tuned for; 8 takes about a quarter less time and often looks the same.")
        .tag("generate");
    s.integer("shape.rough_steps", 6).label("Steps for the rough form").group("Quality")
        .effect("Faster. Below 5 parts tear or go missing.", "As many as the detail gets: slower, and rarely better.").range(0, 50).step(1)
        .help("The first network only decides where the model is solid, and it settles sooner than the detail. With 6 the model came out as with 8 and 12; 0 gives it as many as Steps, and it never gets more than Steps.")
        .tag("generate");
    s.integer("shape.seed", 0).label("Seed").widget("number").group("Variation").range(0, 2147483647).step(1)
        .help("The same seed and settings give the same model. 0 picks a new one each time and records it.")
        .tag("generate");
    s.real("shape.form_guidance", 7.5).label("Form guidance").group("Closeness to the picture")
        .effect("Looser, simpler overall form.", "Sticks to the picture harder; too much makes lumps.").widget("dial").range(1, 15).step(0.1)
        .help("How strictly the rough form follows the picture.")
        .tag("generate").advanced();
    s.real("shape.detail_guidance", 7.5).label("Detail guidance").group("Closeness to the picture")
        .effect("Softer detail.", "Crisper detail; too much adds noise.").widget("dial").range(1, 15).step(0.1)
        .help("How strictly fine detail follows the picture.")
        .tag("generate").advanced();
    s.integer("shape.max_tokens", 49152).label("Detail budget").group("Memory")
        .effect("Less memory; fine detail is thinned out.", "More detail; needs more memory and time.").range(4096, 131072).step(1024)
        .help("Upper limit on detail cells at 1024 and 1536. Lower it if the machine runs out of memory.")
        .when("shape.resolution!=512").tag("generate").advanced();

    s.toggle("mesh.remesh", true).label("Watertight remesh").group("Closed surface")
        .effect("Keeps the raw skin with its holes. For looking, not for printing.", "One closed surface that every slicer accepts.")
        .help("Rebuilds the surface as one closed skin. Leave on for printing.")
        .tag("generate");
    s.toggle("mesh.solid", true).label("Solid inside").group("Closed surface")
        .effect("A thin eggshell with an empty inside.", "A full body. The slicer chooses walls and infill.")
        .help("The networks make a thin skin. On fills it, so the slicer decides walls and infill. Off keeps an eggshell about 0.5% thick.")
        .when("mesh.remesh=on").tag("generate");
    s.integer("mesh.faces", 200000).label("Triangles (details)").group("Detail")
        .effect("Smaller file, visible flat spots.", "Smoother curves, bigger file, slower slicer.").range(100000, 2000000).step(10000)
        .help("Simplifies the surface to about this many triangles. An STL takes 50 bytes for each, so 2,000,000 make a file of 100 MB.")
        .tag("generate");
    s.integer("mesh.smooth", 0).label("Smoothing").group("Detail")
        .effect("Every detail and every stair-step stays.", "Softer surface, less fine detail.").range(0, 30).step(1)
        .help("Passes of shrink-free smoothing. Hides voxel stair-steps, softens fine detail.")
        .tag("generate");
    s.real("mesh.drop", 2).label("Drop loose pieces under").group("Detail")
        .effect("Small loose parts stay.", "Only the larger parts stay.").unit("%").range(0, 50).step(0.5)
        .help("Removes separate pieces smaller than this share of the largest one; 0 keeps all. Parts of real size, such as a wheel, always stay, and are joined to the body when it is close.")
        .tag("generate").advanced();
    s.integer("mesh.band", 0).label("Skin thickness").group("Closed surface")
        .effect("Thinner walls.", "Thicker walls, softer corners.").range(0, 8).step(1)
        .help("Offset of an unfilled skin in voxels. 0 chooses by detail; more thickens thin walls.")
        .when("mesh.remesh=on").when("mesh.solid=off").tag("generate").advanced();

    s.real("print.size", 100).label("Size").group("Scale")
        .effect("A smaller print; thin parts may break.", "A larger print; more time and material.").unit("mm").range(1, 2000).step(1)
        .help("Length of the side chosen below.")
        .tag("generate");
    s.integer("print.sharp", 0).label("Sharpness").group("Surface")
        .effect("Smoother: wrinkles and roughness go.", "Crisper: what is there stands out more.").widget("slider").range(-100, 100).step(1)
        .help("0 leaves the surface as the AI made it. Up to 75 is safe for most models; more can melt small detail, or roughen it. It cannot add what the AI did not make. A finished model can be changed too, in seconds.")
        .tag("generate");
    s.choice("print.axis", "height").label("Size applies to").group("Scale")
        .option("height", "Height", "From the bed to the top.", "M12 3v18M8 7l4-4 4 4M8 17l4 4 4-4")
        .option("longest", "Longest side", "Whichever side is longest.", "M4 20L20 4M20 11V4h-7M4 13v7h7")
        .option("width", "Width", "Left to right.", "M3 12h18M7 8l-4 4 4 4M17 8l4 4-4 4")
        .option("depth", "Depth", "Front to back.", "M5 19L19 9M5 19v-6M5 19h6M19 9v5M19 9h-5")
        .help("The rest scales with it.")
        .tag("generate");
    s.choice("print.base", "none").label("Base").group("Plate under the model")
        .option("none", "None", "Only the model.", "M12 4a3 3 0 1 0 .01 0M7 20v-5a5 5 0 0 1 10 0v5")
        .option("round", "Round", "A disc under the model.", "M12 3a2.500 2.500 0 1 0 .01 0M8 15v-3a4 4 0 0 1 8 0v3M3 18a9 3 0 0 0 18 0a9 3 0 0 0-18 0")
        .option("square", "Square", "A rectangular plate.", "M12 3a2.500 2.500 0 1 0 .01 0M8 14v-2a4 4 0 0 1 8 0v2M3 16h18v4H3z")
        .help("Adds a solid plate under the model. It overlaps the model slightly; slicers join the two.")
        .tag("generate");
    s.real("print.base_height", 3).label("Base height").group("Plate under the model")
        .effect("A thinner plate.", "A sturdier plate.").unit("mm").range(0.4, 50).step(0.2)
        .help("Thickness of the plate.")
        .when("print.base!=none").tag("generate");
    s.real("print.base_margin", 3).label("Base margin").group("Plate under the model")
        .effect("The plate ends close to the model.", "A wider plate that tips over less.").unit("mm").range(0, 100).step(0.5)
        .help("How far the plate reaches past the model.")
        .when("print.base!=none").tag("generate");
    s.toggle("print.upright", true).label("Stand upright").group("Position")
        .effect("As it came, even leaning.", "A leaning model is stood up straight.")
        .help("Turns a model that came out leaning until what it stands on lies level. Look-alike models lean when the lens of their picture is not the one it was told. Left alone where there is nothing level to stand on.")
        .tag("generate").advanced();
    s.real("print.rotate_x", 0).label("Tilt forward").group("Position")
        .effect("Leans back.", "Leans forward.").unit("\xC2\xB0").range(-180, 180).step(1)
        .help("Turn about the left-right axis.")
        .tag("generate").advanced();
    s.real("print.rotate_y", 0).label("Lean sideways").group("Position")
        .effect("Leans to one side.", "Leans to the other side.").unit("\xC2\xB0").range(-180, 180).step(1)
        .help("Turn about the front-back axis.")
        .tag("generate").advanced();
    s.real("print.rotate_z", 0).label("Turn").group("Position")
        .effect("Turns clockwise, seen from above.", "Turns counter-clockwise, seen from above.").unit("\xC2\xB0").range(-180, 180).step(1)
        .help("Turn about the vertical axis.")
        .tag("generate").advanced();
    s.toggle("print.mirror", false).label("Mirror").group("Position")
        .effect("As in the picture.", "Left and right change places.")
        .help("Swaps left and right.")
        .tag("generate").advanced();
    s.choice("print.format", "binary").label("STL type").group("File")
        .option("binary", "Binary", "", "M4 7l8-4 8 4v10l-8 4-8-4zM4 7l8 4 8-4M12 11v10")
        .option("ascii", "Text", "", "M5 6h14M5 11h14M5 16h9")
        .help("Binary is five times smaller and read by every slicer.")
        .tag("generate").advanced();

    s.toggle("texture.enabled", false).label("Make a colored copy").group("Colored copy")
        .effect("Only the STL is made.", "A colored GLB is made as well; takes clearly longer.")
        .help("Runs two more networks and adds a GLB with color. The STL is made from the same surface. With a statue first, the statue is painted in the colors of your picture.")
        .tag("generate");
    s.choice("texture.atlas", "1024").label("Color image size").group("Color image")
        .option("1024", "1K")
        .option("2048", "2K")
        .option("4096", "4K")
        .option("8192", "8K")
        .when("texture.enabled=on").tag("generate")
        .help("Pixels along each side of the color image. 1K suits a screen, 4K a close look.");
    s.choice("texture.resolution", "auto").label("Color detail").group("Color image")
        .option("auto", "Automatic")
        .option("512", "512")
        .option("1024", "1024")
        .help("Grid the color is worked out on.")
        .when("texture.enabled=on").tag("generate").advanced();
    s.choice("texture.unwrap", "xatlas").label("Unwrapping").group("Color image")
        .option("xatlas", "Tight", "Many small patches; wastes little of the image.", "M4 4h7v5H4zM13 4h7v9h-7zM4 11h7v9H4zM13 15h7v5h-7z")
        .option("box", "Fast", "Six projections; quick, with stretched sides.", "M9 3h6v6h6v6h-6v6H9v-6H3V9h6z")
        .help("How the surface is flattened for the color image.")
        .when("texture.enabled=on").tag("generate").advanced();
    s.toggle("texture.normal_map", false).label("Normal map").group("Color image")
        .effect("Plain color.", "Fine relief shows in viewers that support it.")
        .help("Stores fine relief as shading in the GLB.")
        .when("texture.enabled=on").tag("generate").advanced();

    s.integer("queue.concurrent", 1).label("Models at the same time").group("Together")
        .effect("Each model is ready sooner and memory use stays low.", "More people served at once, each more slowly; too many run out of memory.").range(1, 8).step(1)
        .help("How many requests the server works on at once; the rest wait in line. Each one loads the engine and weights again: about 6 GB of memory at Detail 512 with q8 weights, more above. On one graphics card they share its speed. Where the server knows the chip's memory (Linux, AMD chip), it starts no more than fit, whatever this says. Lowering it lets running ones finish.");
    s.toggle("queue.overlap", true).label("Start the next while one is finished").group("Together")
        .effect("The next model starts while the processor makes the last one watertight and smaller: the graphics chip is not needed for that.", "Each model is done completely before the next starts.")
        .help("Finishing takes the processor only, 20 seconds to a few minutes, and up to a few GB of memory at Detail 1024 and above. Turn it off on a machine that runs out of memory.");
    s.integer("queue.max_waiting", 50).label("Longest queue").group("Limits")
        .effect("People are turned away sooner.", "Longer lines and more pictures on disk.").range(1, 1000).step(1)
        .help("New requests are refused beyond this many waiting.");
    s.integer("queue.max_per_person", 5).label("Waiting per person").group("Limits")
        .effect("Nobody can fill the line.", "One person can send large batches.").range(1, 1000).step(1)
        .help("How many requests one browser may have waiting.");
    s.toggle("queue.fair", true).label("Take turns").group("Order")
        .effect("Strictly first come, first served.", "People take turns, whatever they sent.")
        .help("Alternates between people, so one person's batch does not hold up everybody. Off is strictly first come, first served.");
    s.toggle("queue.paused", false).label("Pause").group("Order")
        .effect("Models are made as they come.", "Requests wait until you resume.")
        .help("Finishes the models being made, then waits. Requests are still accepted.");
    s.integer("queue.keep_finished", 30).label("Finished entries kept").group("Limits")
        .effect("A shorter list.", "A longer list, more logs on disk.").range(0, 500).step(1)
        .help("How many finished requests stay listed, with their logs.")
        .advanced();

    s.path("engine.program", "build/engine/trellis-cli").required().label("Engine program").group("Files")
        .help("trellis-cli, built by `make engine`.")
        .tag("local");
    s.path("engine.finisher", "build/engine/meshkiln-finish").required().label("Finishing program").group("Files")
        .help("meshkiln-finish, built by `make engine`.")
        .tag("local");
    s.path("engine.models", "models").required().label("Weights folder").group("Files")
        .help("The .gguf files fetched by `make models`. The AI model page explains the types and links every file.")
        .tag("local");
    s.integer("engine.gpu", 0).label("Graphics card").group("Hardware")
        .effect("-1: the processor, very slow.", "The second, third and further cards.").widget("number").range(-1, 16).step(1)
        .help("0 is the first one. -1 uses the processor, which is very slow.");
    s.choice("engine.backend", "auto").label("Compute backend").group("Hardware")
        .option("auto", "Automatic")
        .option("CUDA", "CUDA")
        .option("Vulkan", "Vulkan")
        .option("ROCm", "ROCm")
        .option("MTL", "Metal")
        .option("CPU", "CPU")
        .help("Automatic uses what the engine was built with.")
        .advanced();
    s.toggle("engine.require_gpu", true).label("Refuse to run without a graphics card").group("Hardware")
        .effect("Falls back to the processor, which can take hours.", "Fails at once with a clear message.")
        .help("Fails at once instead of running for hours on the processor.");
    s.integer("engine.threads", 0).label("Processor threads").group("Hardware")
        .effect("Leaves cores for other programs.", "Faster on the processor, a busier computer.").range(0, 256).step(1)
        .help("For each model being made. 0 uses all of them; the Linux installer sets all but one.")
        .advanced();
    s.integer("engine.priority", 5).label("Yield to other programs").group("Hardware")
        .effect("Models finish sooner; the computer feels slower.", "The computer stays responsive; models take longer.").range(0, 19).step(1)
        .help("0 competes equally, 19 only uses spare time.")
        .advanced();
    s.integer("engine.timeout", 180).label("Give up after").group("Limits")
        .effect("Frees the line from stuck runs sooner.", "Gives slow machines and high detail time to finish.").unit("min").range(1, 2880).step(1)
        .help("A run longer than this is stopped and marked failed.");

    s.choice("parts.cut", "off").label("Pieces to paint apart").group("Pieces")
        .option("off", "One piece", "The whole model in one print.")
        .option("few", "Few", "Up to 6 whole parts: head, body, legs, cape, what is held in a hand, stand.")
        .option("normal", "Normal", "Up to 10: each of those on its own, both hands' things too.")
        .option("many", "Many", "Up to 16: the arms apart as well. More to print, less to mask.")
        .help("Cuts the finished model where one part ends and the next begins, so that each is printed flat and painted on its own. Split pins click into the pieces and hold them: loose ones, or built into a piece too thin for a hole. The whole model is kept too.")
        .tag("generate");
    s.toggle("parts.paint", true).label("Find the parts by colour").group("Pieces")
        .effect("By shape alone: seconds, but clothes stay with the body.", "The picture model colours each part first: a few minutes, better parts.")
        .help("The picture model paints the model from four sides, one colour for each part, and the cuts follow the colours. Without a picture model on this server, the shape alone decides.")
        .when("parts.cut!=off").tag("generate").advanced();
    s.text("parts.list", "").length(0, 1500).label("The pieces").group("Pieces")
        .help("What each piece is, in your own words, one colour for each: \"RED: the head with the helmet; BLUE: the body; ORANGE: the spears on the back\". "
              "The picture model paints the model in these colours and the cuts follow them. Empty: the usual pieces of a model kit. "
              "Colours: RED, BLUE, YELLOW, GREEN, MAGENTA, CYAN, ORANGE.")
        .check([](const std::string& v) { std::vector<Piece> p; std::string e; return v.empty() || piecesOf(v, p, e) ? std::string() : e; })
        .when("parts.cut!=off").when("parts.paint=on").tag("generate").advanced();
    s.toggle("parts.first", false).label("Show the parts before cutting").group("Pieces")
        .effect("Cut at once.", "The model is marked in colours and waits: you look, change the pieces if they are wrong, and then say cut.")
        .help("The colours are kept with the model, so cutting afterwards takes seconds.")
        .when("parts.cut!=off").when("parts.paint=on").tag("generate").advanced();
    s.real("parts.fit", 0.12).label("Room in the joints").group("Pieces")
        .effect("Tight: for a well tuned printer.", "Loose: goes together easily, may need a drop of glue.").unit("mm").range(0, 0.5).step(0.01)
        .help("The gap left on every side of a pin and between two pieces. The small test block that comes with the pieces shows which gap clicks and holds on your printer; its dots 1 to 5 mean 0.05, 0.10, 0.15, 0.20 and 0.28 mm.")
        .when("parts.cut!=off").tag("generate").advanced();
    s.path("parts.program", "build/splitter/meshkiln-split").required().label("Cutting program").group("Files")
        .help("Built by `make splitter`.")
        .tag("local");

    s.choice("draw.model", "turbo").label("Picture model").group("Model")
        .option("turbo", "Qwen-Image 2.1 Turbo", "Faithful to your pictures, in eight steps.")
        .option("qwen", "Qwen-Image 2.1", "The full version of it: about four times as slow.")
        .option("flux2", "FLUX.2 klein 4B", "Four steps, so much quicker.")
        .option("flux3", "FLUX.3 klein", "Newer than FLUX.2, and larger.")
        .help("Draws pictures from words. Switch it on the AI model page or beside the words: there it is also loaded and tried at once.");
    s.choice("draw.precision", "standard").label("Precision").group("Model")
        .option("standard", "Standard", "The smaller files: about 12 GB in memory.")
        .option("full", "Full", "Cleaner faces and fine parts. About 21 GB in memory.")
        .help("How exactly Qwen-Image and its Turbo are stored: twice the size at full precision. Where the full files are missing, or for another model, the standard ones are used. The installer gets and turns on the full ones only when asked (--full-pictures); they are meant for a graphics chip with 48 GB or more, where they are also the quicker ones.");
    s.toggle("draw.keep", true).label("Keep it in memory").group("Model")
        .effect("Loaded for each picture.", "Always ready: a picture starts at once.")
        .help("The picture model stays in the graphics chip's memory while no 3D model is made. It makes room when one starts and comes back afterwards, unless it may stay beside them. Turbo takes about 12 GB.");
    s.toggle("draw.beside", false).label("Stay beside 3D models").group("Model")
        .effect("Makes room for each 3D model, and is loaded again for the next picture.", "Both stay in memory: a picture starts at once, also right after a 3D model.")
        .help("The picture model keeps its place in memory while 3D models are made. They still take turns on the graphics chip. For a chip with 22 GB or more: Turbo holds 14 GB at rest. Where the server knows the chip's memory (Linux, AMD chip), a 3D model that does not fit beside it is made without it, and it comes back afterwards.")
        .when("draw.keep=on");
    s.integer("draw.concurrent", 1).label("Pictures at the same time").group("Model")
        .effect("One after the other: each is ready soonest, and the model is in memory once.", "More people see their picture grow at once, each more slowly, and each one loads the model into the graphics chip's memory once more.").range(1, 4).step(1)
        .help("They share the graphics chip's speed, so together they take as long as one after the other. Each needs the model's memory for itself while it draws: about 21 GB for Turbo, 30 GB at full precision. The server draws no more at once than fit where it knows the chip's memory (AMD on Linux): 3 of Turbo or 2 at full precision in 65 GB. The further copies leave the memory when no picture waits and before a 3D model is made.");
    s.path("draw.server", "build/painter/bin/sd-server").label("Drawing program that stays").group("Files")
        .help("sd-server of stable-diffusion.cpp, built by `make painter`. Without it the model is loaded for each picture.")
        .when("draw.keep=on").tag("local");
    s.path("draw.program", "build/painter/bin/sd-cli").required().label("Drawing program").group("Files")
        .help("sd-cli of stable-diffusion.cpp, built by `make painter`.")
        .tag("local");
    s.path("draw.models", "models-image").required().label("Picture models folder").group("Files")
        .help("Filled by tools/get-models.sh qwen-image, qwen-turbo, flux2-klein and flux3-klein.")
        .tag("local");

    s.path("folders.converted", "CONVERTED").required().label("Finished models").group("On disk")
        .help("Every STL lands here. Relative paths start at the folder the server was started in.")
        .tag("local");
    s.path("folders.work", "work").required().label("Unfinished work").group("On disk")
        .help("The queue, pictures waiting, and logs.")
        .tag("local");

    s.secret("access.password").label("Settings password").group("These screens").length(6, 200).env("MESHKILN_PASSWORD")
        .help("Empty lets anyone change these screens. With one, changes and other people's requests need it.");
    s.toggle("access.anyone_deletes", true).label("Anyone may delete and rename models").group("Models")
        .effect("Only someone with the settings password may.", "Everyone on the network may.")
        .help("Deleted models move to the .trash folder inside the finished models folder.");
    s.list("access.hosts", inix::Host).label("Extra host names").group("Network")
        .help("Names this server is reached by, beyond IP addresses, localhost, plain names and .local, .lan or .home names.")
        .tag("local");

    s.choice("view.theme", "dark").label("Colors").group("Look")
        .option("dark", "Dark", "", "M20 14A8 8 0 1 1 10 4a7 7 0 0 0 10 10z")
        .option("light", "Light", "", "M12 8a4 4 0 1 0 .01 0M12 2v2M12 20v2M2 12h2M20 12h2M5 5l1.500 1.500M17.500 17.500L19 19M19 5l-1.500 1.500M6.500 17.500L5 19")
        .option("auto", "Follow the device", "", "M4 5h16v11H4zM9 20h6M12 16v4")
        .help("The page and these screens, for everybody.");
    s.text("view.title", "MeshKiln").required().length(1, 40).label("Name on the page").group("Look")
        .help("Shown at the top of the page and on the browser tab.");
    s.choice("view.per_page", "24").label("Models per page").group("Look")
        .option("12", "12")
        .option("24", "24")
        .option("48", "48")
        .option("96", "96")
        .help("How many finished models the list shows before a second page.");
    s.real("view.bed_x", 256).label("Bed width").group("Printer").widget("slider").unit("mm").range(50, 2000).step(1)
        .help("Your printer's bed, drawn under the model.");
    s.real("view.bed_y", 256).label("Bed depth").group("Printer").unit("mm").range(50, 2000).step(1)
        .help("Front to back. A model larger than the bed is marked.");
    s.real("view.bed_z", 256).label("Print height").group("Printer").unit("mm").range(50, 2000).step(1)
        .help("The tallest print your printer can make.");
    s.real("view.density", 1.24).label("Material density").group("Printer")
        .effect("A lighter estimate.", "A heavier estimate.").unit("g/cm\xC2\xB3").range(0.5, 10).step(0.01)
        .help("PLA 1.24, PETG 1.27, resin about 1.15.");

    s.add("server.host", inix::Host, "127.0.0.1").label("Listen on").group("Address").required().suggest("127.0.0.1").suggest("0.0.0.0").env("MESHKILN_HOST")
        .help("127.0.0.1 is this computer only. 0.0.0.0 opens it to the network.")
        .tag("local").restart();
    s.integer("server.port", 8080).label("Port").group("Address").range(1, 65535).step(1).widget("number").env("MESHKILN_PORT")
        .tag("local").restart()
        .help("The number after the colon in the address, as in http://localhost:8080/.");
    s.integer("server.upload_mb", 25).label("Largest picture").group("Limits")
        .effect("Phone photos may be refused.", "Bigger pictures, more memory while uploading.").unit("MB").range(1, 200).step(1)
        .help("Per picture.");

    return s;
}
}  // namespace

// Seven that the cutter tells apart by hue however the picture model shades them. Purple is not among them: it comes
// out as blue (spec.md, E87).
const char* const kPaints[7][2] = {{"RED", "#ff0000"}, {"BLUE", "#0060ff"}, {"YELLOW", "#ffe600"}, {"GREEN", "#00c000"},
                                   {"MAGENTA", "#ff00ff"}, {"CYAN", "#00ffff"}, {"ORANGE", "#ff8000"}};

std::string paintsOf(const std::string& list) {
    std::vector<Piece> p;
    std::string err, out;
    if (!piecesOf(list, p, err)) return "";
    for (size_t i = 0; i < p.size(); ++i) for (size_t k = 0; k < sizeof kPaints / sizeof kPaints[0]; ++k) if (p[i].color == kPaints[k][0]) out += (out.empty() ? "" : ",") + std::string(kPaints[k][1] + 1);
    return out;
}

std::string usualPieces(bool small) {
    return std::string("RED: the whole head, with face, hair, helmet, hat and horns; ") +
        (small ? "BLUE: the whole upper body, with neck, chest and belt; ORANGE: both arms, with shoulder armour, sleeves, elbows, gloves and hands; "
               : "BLUE: the whole upper body, with neck, chest, both arms, sleeves, shoulder armour, elbows, gloves, hands and belt; ") +
        "YELLOW: the whole lower body, with hips, skirt, both legs, trousers, knees, boots and feet; GREEN: the cape, cloak, wings or tail; "
        "MAGENTA: every thing held in a hand, such as a sword or a shield, all of it; CYAN: the stand under the feet";
}

bool piecesOf(const std::string& list, std::vector<Piece>& out, std::string& err) {
    out.clear();
    for (size_t at = 0; at <= list.size();) {
        const size_t end = std::min(list.find(';', at), list.size());
        std::string one = list.substr(at, end - at);
        at = end + 1;
        const size_t a = one.find_first_not_of(" \t"), colon = one.find(':');
        if (a == std::string::npos) continue;   // nothing between two semicolons
        if (colon == std::string::npos) { err = "Give each piece a colour and what it is, like \"RED: the head\"."; return false; }
        Piece p;
        for (size_t i = a; i < colon; ++i) if (one[i] != ' ') p.color += (char)std::toupper((unsigned char)one[i]);
        for (size_t i = colon + 1; i < one.size(); ++i) {
            const unsigned char c = (unsigned char)one[i];
            if (c < 32 || c == 127) continue;
            if (c == ' ' && (p.words.empty() || p.words[p.words.size() - 1] == ' ')) continue;
            p.words += (char)c;
        }
        while (!p.words.empty() && (p.words[p.words.size() - 1] == ' ' || p.words[p.words.size() - 1] == '.')) p.words.erase(p.words.size() - 1);
        bool known = false;
        for (size_t i = 0; i < sizeof kPaints / sizeof kPaints[0]; ++i) known = known || p.color == kPaints[i][0];
        if (!known) { err = "\"" + p.color.substr(0, 20) + "\" is not one of the colours: RED, BLUE, YELLOW, GREEN, MAGENTA, CYAN, ORANGE."; return false; }
        for (size_t i = 0; i < out.size(); ++i) if (out[i].color == p.color) { err = p.color + " is given twice. Each piece needs a colour of its own."; return false; }
        if (p.words.empty()) { err = "Say what the " + p.color + " piece is."; return false; }
        if (p.words.size() > 160) { err = "The " + p.color + " piece has too many words: 160 letters at most."; return false; }
        out.push_back(p);
    }
    if (out.size() < 2 || out.size() > sizeof kPaints / sizeof kPaints[0]) { err = "Give two to seven pieces."; return false; }
    return true;
}

const inix::Schema& schema() {
    static const inix::Schema s = build();
    return s;
}

std::string text(const Values& v, const std::string& key) {
    const Values::const_iterator i = v.find(key);
    if (i != v.end()) return i->second;
    const inix::Param* p = schema().find(key);
    return p ? p->def() : "";
}
double real(const Values& v, const std::string& key) { return std::strtod(text(v, key).c_str(), NULL); }
int integer(const Values& v, const std::string& key) { return (int)real(v, key); }
bool on(const Values& v, const std::string& key) { return text(v, key) == "on"; }

}  // namespace mk
