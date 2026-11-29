// Creatures, elements, facts and villagers. New creatures go at the END of SP, saves count creatures by their place in the list.
#include "mm.h"

#define SPC(n, c, g, col, h, w, s, x, r, p, sp, sk, mv, pw, f) {n, c, g, HEX(col), h, w, s, x, r, p, sp, sk, mv, pw, f}
#define NIGHTISH (DP_DUSK | DP_NIGHT)

const Species SP[] = {
    // ---- bugs, caught with the net ----
    SPC("Cabbage White", C_BUG, U'Ж', 0xF0F0E0, H_GRASS | H_FLOWER, DP_DAWN | DP_DAY | DP_DUSK, S_NOWINTER, X_DRY, 1, 40, 20, 2, M_FLUTTER, 0, "Butterflies taste with their feet. Landing on a leaf is also tasting it."),
    SPC("Monarch", C_BUG, U'Ж', 0xF08820, H_GRASS | H_FLOWER, DP_DAY, S_SUMMER | S_AUTUMN, X_DRY, 3, 280, 22, 3, M_FLUTTER, 0, "Monarchs fly thousands of kilometers south each autumn. Their grandchildren fly back."),
    SPC("Swallowtail", C_BUG, U'Ж', 0xF0D828, H_FLOWER | H_TREE, DP_DAY, S_SPRING | S_SUMMER, X_DRY, 2, 160, 24, 3, M_FLUTTER, 0, "A swallowtail caterpillar pokes out a smelly orange horn from its head when bothered."),
    SPC("Luna Moth", C_BUG, U'ж', 0xB8F0B8, H_TREE | H_LIGHT, DP_NIGHT, S_SPRING | S_SUMMER, X_DRY, 4, 900, 16, 3, M_FLUTTER, 0, "An adult luna moth has no mouth. It lives about a week, just long enough to find a mate."),
    SPC("Hawk Moth", C_BUG, U'ж', 0xC8A878, H_FLOWER | H_LIGHT, NIGHTISH, S_SUMMER, X_DRY, 2, 220, 30, 3, M_FLUTTER, 0, "A hawk moth hovers at a flower and drinks nectar through a tongue as long as its body."),
    SPC("Honey Bee", C_BUG, U'¤', 0xF0C020, H_FLOWER, DP_DAY, S_NOWINTER, X_DRY, 1, 50, 22, 2, M_FLUTTER, 0, "A honey bee makes only about a twelfth of a teaspoon of honey in her whole life."),
    SPC("Bumblebee", C_BUG, U'¤', 0xC8A010, H_FLOWER, DP_DAWN | DP_DAY, S_NOWINTER, X_DRY, 2, 90, 18, 2, M_FLUTTER, 0, "Bumblebees shiver to warm up their flight muscles, so they can fly on chilly days."),
    SPC("Dragonfly", C_BUG, U'╪', 0x30A8E8, H_SHORE, DP_DAY, S_SUMMER | S_AUTUMN, X_DRY, 2, 220, 36, 4, M_FLUTTER, 0, "A dragonfly catches more than nine out of ten of the bugs it chases."),
    SPC("Damselfly", C_BUG, U'╫', 0x40E0D0, H_SHORE, DP_DAY, S_SPRING | S_SUMMER, X_DRY, 2, 120, 26, 3, M_FLUTTER, 0, "A damselfly folds its wings along its body when it rests. A dragonfly holds them out flat."),
    SPC("Firefly", C_BUG, U'•', 0xD0F830, H_GRASS | H_SHORE, NIGHTISH, S_SUMMER, X_DRY, 2, 150, 10, 1, M_FLUTTER, 0, "A firefly makes light with almost no heat. Few lamps are so efficient."),
    SPC("Ladybug", C_BUG, U'●', 0xE02828, H_GRASS | H_FLOWER, DP_DAY, S_NOWINTER, X_DRY, 1, 45, 8, 1, M_STILL, 0, "A ladybug can eat thousands of aphids in her life. Gardeners love her."),
    SPC("Stag Beetle", C_BUG, U'Ø', 0x7A4020, H_TREE, NIGHTISH, S_SUMMER, X_DRY, 3, 420, 6, 2, M_STILL, 0, "Male stag beetles wrestle with their huge jaws, much like deer with antlers."),
    SPC("Rhino Beetle", C_BUG, U'Θ', 0x5A3C28, H_TREE | H_FOREST, DP_NIGHT, S_SUMMER, X_ANY, 4, 800, 6, 2, M_STILL, 0, "A rhinoceros beetle can carry many times its own weight on its back."),
    SPC("Grasshopper", C_BUG, U'ƒ', 0x88D838, H_GRASS, DP_DAY, S_SUMMER | S_AUTUMN, X_DRY, 1, 40, 30, 3, M_HOP, 0, "A grasshopper has its ears on its belly."),
    SPC("Field Cricket", C_BUG, U'ƒ', 0x806028, H_GRASS | H_ANY, NIGHTISH, S_SUMMER | S_AUTUMN, X_DRY, 1, 40, 26, 2, M_HOP, 0, "Crickets chirp by rubbing their wings together. Warmer nights make them chirp faster."),
    SPC("Praying Mantis", C_BUG, U'¥', 0x98E048, H_TREE | H_FLOWER, DP_DAY, S_SUMMER | S_AUTUMN, X_DRY, 3, 380, 6, 2, M_STILL, 0, "A mantis can turn its head to look behind itself. Hardly any other insect can."),
    SPC("Cicada", C_BUG, U'Ŧ', 0x305830, H_TREE, DP_DAY, S_SUMMER, X_DRY, 2, 200, 6, 2, M_STILL, 0, "Some cicadas spend 17 years underground, then all come out at once to sing."),
    SPC("Stick Insect", C_BUG, U'/', 0x906838, H_TREE | H_FOREST, DP_DAY | DP_DUSK, S_NOWINTER, X_DRY, 3, 330, 4, 1, M_STILL, 0, "A stick insect freezes and sways like a twig in the wind so nobody sees it."),
    SPC("Pill Bug", C_BUG, U'o', 0x9898A0, H_ROCK | H_FOREST | H_SHORE, DP_ALL, S_ALL, X_ANY, 1, 25, 4, 0, M_WALK, 0, "A pill bug rolls into a ball when scared. It is a crustacean, a cousin of the crab."),
    SPC("Garden Spider", C_BUG, U'╬', 0xD8B838, H_TREE | H_FLOWER, DP_DAWN | DP_DAY, S_SUMMER | S_AUTUMN, X_DRY, 2, 140, 4, 1, M_STILL, 0, "A spider is not an insect. It has eight legs, no antennae and two body parts."),
    SPC("Snail", C_BUG, U'@', 0xC8A068, H_GRASS | H_SHORE, DP_DAWN | DP_DUSK | DP_NIGHT, S_ALL, X_RAIN, 1, 35, 3, 0, M_WALK, 0, "A snail's tongue is a ribbon covered in thousands of tiny teeth."),
    SPC("Earthworm", C_BUG, U'~', 0xE89898, H_GRASS | H_DIRT, DP_ALL, S_NOWINTER, X_RAIN, 1, 20, 3, 0, M_SLITHER, 0, "An earthworm breathes through its skin. Five pairs of tubes pump its blood."),
    SPC("Snow Flea", C_BUG, U'·', 0x88B8E8, H_ANY, DP_DAY, S_WINTER, X_ANY, 2, 80, 20, 1, M_HOP, 0, "Snow fleas are springtails, not fleas. They leap across snow with a little tail spring."),
    SPC("Winter Crane Fly", C_BUG, U'¦', 0xD0D8E0, H_ANY, DP_DAY, S_WINTER, X_DRY, 3, 180, 14, 2, M_FLUTTER, 0, "Winter crane flies dance in swarms on mild winter days."),
    SPC("Centipede", C_BUG, U'≈', 0xB05838, H_ROCK | H_FOREST, DP_NIGHT, S_ALL, X_ANY, 2, 90, 14, 2, M_SLITHER, 0, "A centipede has one pair of legs on each body segment. A millipede has two."),
    SPC("Paper Wasp", C_BUG, U'¤', 0xD8A838, H_TREE | H_LIGHT, DP_DAY, S_SUMMER | S_AUTUMN, X_DRY, 2, 80, 22, 3, M_FLUTTER, 0, "Paper wasps chew wood into pulp and build their nests out of paper."),
    // ---- reptiles ----
    SPC("Green Anole", C_REPT, U'ł', 0x48C848, H_TREE | H_ROCK, DP_DAY, S_NOWINTER, X_DRY, 2, 110, 40, 3, M_SCURRY, 0, "An anole puffs out a bright flap under its chin to show off or warn a rival."),
    SPC("Fence Lizard", C_REPT, U'ł', 0x98906C, H_ROCK | H_SAND, DP_DAY, S_WARM | S_AUTUMN, X_DRY, 1, 70, 44, 3, M_SCURRY, 0, "A lizard can drop its tail to escape. The tail keeps wriggling to distract the grabber."),
    SPC("Five-lined Skink", C_REPT, U'ł', 0x3858B0, H_FOREST | H_ROCK, DP_DAY, S_NOWINTER, X_DRY, 2, 150, 40, 3, M_SCURRY, 0, "Young skinks have bright blue tails that lure a hungry hunter away from the head."),
    SPC("Slow Worm", C_REPT, U'§', 0xC8A870, H_GRASS | H_ROCK, DP_DAWN | DP_DUSK, S_NOWINTER, X_ANY, 3, 260, 8, 2, M_SLITHER, 0, "A slow worm looks like a snake but is a legless lizard. It can blink, and a snake cannot."),
    SPC("Garter Snake", C_REPT, U'§', 0xA8C838, H_GRASS | H_SHORE, DP_DAY, S_NOWINTER, X_DRY, 1, 90, 26, 3, M_SLITHER, 0, "Garter snakes sleep through winter in big tangled groups to keep each other warm."),
    SPC("Ring-necked Snake", C_REPT, U'§', 0x505860, H_FOREST | H_ROCK, NIGHTISH, S_NOWINTER, X_ANY, 3, 300, 14, 2, M_SLITHER, 0, "A ring-necked snake curls its tail to flash a bright belly as a warning."),
    SPC("Painted Turtle", C_REPT, U'Ω', 0x40A060, H_SHORE, DP_DAY, S_NOWINTER, X_DRY, 2, 180, 5, 3, M_STILL, 0, "Painted turtles sleep through winter on the bottom of a pond, breathing a little through their skin."),
    SPC("Box Turtle", C_REPT, U'Ω', 0x907040, H_FOREST | H_GRASS, DP_DAY | DP_DUSK, S_NOWINTER, X_ANY, 3, 420, 4, 2, M_STILL, 0, "A box turtle can shut its shell like a box. Some live past fifty years."),
    SPC("Gecko", C_REPT, U'ł', 0xE8C0B0, H_LIGHT | H_ROCK, DP_NIGHT, S_WARM, X_DRY, 2, 160, 36, 3, M_SCURRY, 0, "Gecko toes are covered in tiny hairs that grip walls without any glue."),
    SPC("Snapping Turtle", C_REPT, U'Ω', 0x4C5C38, H_POND | H_RIVER, DP_ALL, S_NOWINTER, X_ANY, 4, 900, 8, 0, M_SWIM, 7, "A snapping turtle waits in the mud and strikes with a very fast neck."),
    // ---- amphibians ----
    SPC("American Toad", C_AMPH, U'ö', 0xA06C3C, H_GRASS | H_SHORE, NIGHTISH, S_NOWINTER, X_ANY, 1, 60, 24, 2, M_HOP, 0, "A toad does not drink with its mouth. It soaks up water through its belly skin."),
    SPC("Green Frog", C_AMPH, U'ö', 0x40B848, H_SHORE, DP_DAY | DP_DUSK, S_NOWINTER, X_ANY, 1, 70, 30, 3, M_HOP, 0, "A frog pulls its eyeballs down to help push its food down its throat."),
    SPC("Gray Tree Frog", C_AMPH, U'ö', 0x88A890, H_TREE, DP_NIGHT, S_WARM, X_RAIN, 2, 130, 26, 2, M_HOP, 0, "A gray tree frog can shift its color to match the bark it sits on."),
    SPC("Spring Peeper", C_AMPH, U'ö', 0xC8A878, H_SHORE | H_FOREST, NIGHTISH, S_SPRING, X_ANY, 3, 240, 26, 2, M_HOP, 0, "A spring peeper is smaller than a coin, but its call carries across a whole pond."),
    SPC("Bullfrog", C_AMPH, U'ö', 0x287830, H_SHORE, DP_NIGHT, S_SUMMER, X_ANY, 3, 320, 24, 3, M_HOP, 0, "A male bullfrog guards a bit of shore with a booming call."),
    SPC("Fire Salamander", C_AMPH, U'ʒ', 0xE8C820, H_FOREST | H_SHORE, DP_NIGHT, S_NOWINTER, X_RAIN, 3, 360, 6, 2, M_SLITHER, 0, "A fire salamander wears bright yellow and black to say: I taste awful."),
    SPC("Red-spotted Newt", C_AMPH, U'ʒ', 0xD87028, H_POND, DP_DAY | DP_DUSK, S_NOWINTER, X_ANY, 2, 150, 8, 0, M_SWIM, 2, "A newt can regrow a lost leg, and even parts of its eye."),
    SPC("Axolotl", C_AMPH, U'Ʒ', 0xF8A8B8, H_POND, DP_ALL, S_ALL, X_ANY, 5, 1800, 8, 0, M_SWIM, 4, "An axolotl never grows up. It keeps its feathery gills and can regrow whole limbs."),
    SPC("Wood Frog", C_AMPH, U'ö', 0x9C7048, H_FOREST, DP_DAY, S_SPRING | S_AUTUMN, X_RAIN, 3, 200, 28, 3, M_HOP, 0, "A wood frog can freeze solid in winter, then thaw out alive in spring."),
    SPC("Tadpole", C_AMPH, U',', 0x586870, H_POND | H_RIVER, DP_DAY, S_SPRING | S_SUMMER, X_ANY, 1, 30, 10, 0, M_SWIM, 1, "A tadpole breathes with gills. Later it grows lungs and legs and hops onto land."),
    // ---- small mammals ----
    SPC("Field Mouse", C_MAM, U'm', 0xA89878, H_GRASS | H_ANY, DP_ALL, S_ALL, X_ANY, 1, 50, 42, 3, M_SCURRY, 0, "A mouse's front teeth never stop growing. Gnawing keeps them short."),
    SPC("Meadow Vole", C_MAM, U'v', 0x886848, H_GRASS, DP_DAWN | DP_DAY | DP_DUSK, S_NOWINTER, X_ANY, 1, 45, 38, 3, M_SCURRY, 0, "A vole digs little tunnels under the grass and nibbles roots and seeds."),
    SPC("Common Shrew", C_MAM, U's', 0x605848, H_GRASS | H_FOREST, DP_ALL, S_ALL, X_ANY, 2, 140, 46, 3, M_SCURRY, 0, "A shrew must eat every few hours or it starves. Its heart races all day."),
    SPC("Harvest Mouse", C_MAM, U'm', 0xD08838, H_GRASS, DP_DAY, S_SUMMER | S_AUTUMN, X_DRY, 3, 280, 30, 3, M_SCURRY, 0, "A harvest mouse weaves a ball-shaped nest in tall grass and grips stems with its tail."),
    SPC("Hazel Dormouse", C_MAM, U'd', 0xE0A850, H_TREE, DP_NIGHT, S_NOWINTER, X_DRY, 4, 750, 20, 2, M_SCURRY, 0, "A dormouse sleeps through about half the year, curled up in a tight ball."),
    SPC("Star-nosed Mole", C_MAM, U'n', 0x504858, H_DIRT | H_GRASS, DP_ALL, S_ALL, X_RAIN, 4, 920, 10, 2, M_STILL, 0, "A star-nosed mole feels its world with 22 fleshy fingers on the end of its nose."),
    SPC("Hedgehog", C_MAM, U'Ħ', 0xA88858, H_GRASS | H_FOREST, NIGHTISH, S_NOWINTER, X_DRY, 2, 220, 14, 2, M_SCURRY, 0, "A hedgehog has about five thousand spines. It rolls into a ball when scared."),
    SPC("Little Brown Bat", C_MAM, U'w', 0x785890, H_LIGHT | H_SHORE, NIGHTISH, S_NOWINTER, X_DRY, 2, 240, 36, 3, M_FLUTTER, 0, "Bats are the only mammals that truly fly. Many find bugs by listening for echoes."),
    SPC("Chipmunk", C_MAM, U'c', 0xC88838, H_TREE | H_ROCK | H_FOREST, DP_DAY, S_NOWINTER, X_DRY, 1, 90, 40, 3, M_SCURRY, 0, "A chipmunk packs seeds into its cheek pouches and hauls them home."),
    SPC("Red Squirrel", C_MAM, U'q', 0xC85830, H_TREE, DP_DAY, S_ALL, X_DRY, 1, 110, 40, 4, M_SCURRY, 0, "A squirrel forgets where it buried some nuts. Those nuts grow into trees."),
    SPC("Gray Squirrel", C_MAM, U'q', 0xA8A8B0, H_TREE | H_GRASS, DP_DAY, S_ALL, X_DRY, 1, 100, 40, 4, M_SCURRY, 0, "A squirrel's tail is a blanket, a balance pole and a flag for signaling."),
    SPC("Flying Squirrel", C_MAM, U'×', 0xC0B0D8, H_TREE, DP_NIGHT, S_ALL, X_DRY, 4, 900, 36, 3, M_SCURRY, 0, "A flying squirrel glides on a flap of skin stretched between its wrist and ankle."),
    SPC("Cottontail", C_MAM, U'r', 0xD8D0C0, H_GRASS, DP_DAWN | DP_DUSK, S_ALL, X_DRY, 2, 160, 50, 5, M_HOP, 0, "A rabbit can see almost all the way around its head without turning."),
    SPC("Least Weasel", C_MAM, U'z', 0xC89860, H_GRASS | H_ROCK, DP_DAWN | DP_DUSK, S_ALL, X_DRY, 4, 700, 52, 4, M_SCURRY, 0, "The least weasel is the smallest meat eater on Earth. It fits down a mouse hole."),
    SPC("Stoat", C_MAM, U'z', 0xE8E0D0, H_GRASS | H_ROCK, DP_DAWN | DP_DUSK, S_COOL, X_DRY, 4, 650, 52, 4, M_SCURRY, 0, "A stoat turns white in winter. Its white winter coat is called ermine."),
    SPC("Pika", C_MAM, U'p', 0x9890A0, H_ROCK, DP_DAY, S_SUMMER | S_AUTUMN, X_DRY, 4, 800, 34, 3, M_SCURRY, 0, "A pika stacks piles of dry grass in summer to eat all winter."),
    SPC("Opossum", C_MAM, U'δ', 0xC8B8B0, H_ANY, DP_NIGHT, S_ALL, X_ANY, 3, 360, 16, 2, M_WALK, 0, "An opossum has 50 teeth, more than any other land mammal in North America."),
    SPC("Striped Skunk", C_MAM, U'Ŭ', 0x383840, H_GRASS | H_FOREST, DP_DUSK | DP_NIGHT, S_NOWINTER, X_ANY, 3, 340, 14, 2, M_WALK, 0, "A skunk stamps and lifts its tail first. The spray is the last warning."),
    SPC("Muskrat", C_MAM, U'ɲ', 0x6C4C30, H_RIVER | H_POND, DP_DUSK | DP_NIGHT | DP_DAWN, S_ALL, X_ANY, 3, 320, 14, 0, M_SWIM, 3, "A muskrat builds a dome house of reeds with a door that opens under water."),
    SPC("Platypus", C_MAM, U'○', 0x887868, H_RIVER, DP_DAWN | DP_DUSK, S_ALL, X_ANY, 5, 3200, 12, 0, M_SWIM, 6, "The platypus is a mammal that lays eggs. Its bill feels the faint buzz of prey."),
    // ---- birds, mostly corvids ----
    SPC("American Crow", C_BIRD, U'♪', 0x383848, H_ANY, DP_DAWN | DP_DAY, S_ALL, X_ANY, 1, 120, 22, 6, M_BIRD, 0, "Crows remember human faces for years, and teach their friends who to watch out for."),
    SPC("Common Raven", C_BIRD, U'♪', 0x483C78, H_ANY | H_ROCK, DP_DAY, S_ALL, X_DRY, 3, 420, 24, 7, M_BIRD, 0, "Ravens solve puzzles that take several steps, and may plan ahead."),
    SPC("Magpie", C_BIRD, U'♪', 0xF0F0F8, H_GRASS, DP_DAY, S_ALL, X_DRY, 2, 220, 22, 6, M_BIRD, 0, "Magpies can recognize themselves in a mirror, a test few animals pass."),
    SPC("Eurasian Jay", C_BIRD, U'♪', 0xD09080, H_TREE | H_FOREST, DP_DAY, S_ALL, X_DRY, 2, 230, 24, 6, M_BIRD, 0, "A jay buries thousands of acorns each autumn. The forgotten ones become oak trees."),
    SPC("Blue Jay", C_BIRD, U'♪', 0x4888F0, H_TREE, DP_DAY, S_ALL, X_DRY, 2, 240, 24, 6, M_BIRD, 0, "A blue jay's feathers are not blue paint. Tiny shapes in them bend light into blue."),
    SPC("Jackdaw", C_BIRD, U'♪', 0x6C7488, H_ANY, DP_DAWN | DP_DAY, S_ALL, X_ANY, 2, 200, 22, 6, M_BIRD, 0, "Jackdaws usually mate for life, and a pair sticks close even in a big flock."),
    SPC("Rook", C_BIRD, U'♪', 0x282838, H_GRASS, DP_DAWN | DP_DAY, S_ALL, X_ANY, 2, 190, 22, 6, M_BIRD, 0, "Rooks nest in noisy colonies high in the trees. A rookery can hold hundreds of nests."),
    SPC("Nutcracker", C_BIRD, U'♪', 0xB0B4B8, H_FOREST | H_TREE, DP_DAY, S_AUTUMN | S_WINTER, X_DRY, 4, 700, 24, 6, M_BIRD, 0, "A nutcracker hides tens of thousands of pine seeds in a season and finds most of them."),
    SPC("Robin", C_BIRD, U'♪', 0xE86830, H_GRASS, DP_DAWN | DP_DAY, S_ALL, X_ANY, 1, 110, 22, 4, M_BIRD, 0, "Robins sense Earth's magnetic field to find their way when they migrate."),
    SPC("House Sparrow", C_BIRD, U'♪', 0xB88C58, H_GRASS | H_ANY, DP_DAY, S_ALL, X_ANY, 1, 60, 24, 4, M_BIRD, 0, "Sparrows take dust baths to keep their feathers clean."),
    SPC("Wren", C_BIRD, U'♪', 0xA88050, H_FOREST | H_TREE, DP_DAWN | DP_DAY, S_ALL, X_ANY, 2, 140, 28, 4, M_BIRD, 0, "A tiny wren sings a song that is as loud as a bird many times its size."),
    SPC("Barn Owl", C_BIRD, U'♪', 0xF4ECD8, H_GRASS | H_LIGHT, DP_NIGHT, S_ALL, X_DRY, 4, 800, 22, 5, M_BIRD, 0, "An owl cannot move its eyes in their sockets, so it turns its head almost all the way round."),
    SPC("Kingfisher", C_BIRD, U'♪', 0x20B0F8, H_SHORE, DP_DAY, S_ALL, X_DRY, 4, 650, 26, 5, M_BIRD, 0, "A kingfisher dives for fish, and its beak slips in with hardly a splash."),
    SPC("Hummingbird", C_BIRD, U'♪', 0x40E090, H_FLOWER, DP_DAY, S_SPRING | S_SUMMER, X_DRY, 4, 700, 48, 4, M_FLUTTER, 0, "A hummingbird beats its wings dozens of times a second, and can hover and fly backward."),
    // ---- things in the water, caught with the rod ----
    SPC("Minnow", C_FISH, U'·', 0xA8C0D8, H_RIVER | H_POND, DP_ALL, S_ALL, X_ANY, 1, 20, 30, 0, M_SWIM, 1, "Minnows swim in schools. Each one watches its neighbors so they all turn together."),
    SPC("Stickleback", C_FISH, U'·', 0x90A880, H_RIVER | H_POND, DP_ALL, S_ALL, X_ANY, 1, 40, 26, 0, M_SWIM, 1, "A male stickleback builds a nest and guards the eggs."),
    SPC("Chub", C_FISH, U'·', 0xA8A890, H_RIVER, DP_ALL, S_ALL, X_ANY, 1, 55, 20, 0, M_SWIM, 2, "A chub eats almost anything: bugs, snails, even small fish."),
    SPC("Perch", C_FISH, U'·', 0x98B048, H_RIVER | H_POND, DP_DAWN | DP_DAY | DP_DUSK, S_ALL, X_ANY, 1, 90, 22, 0, M_SWIM, 3, "A perch has a spiny fin on its back. Young perch hunt in schools."),
    SPC("Brown Trout", C_FISH, U'·', 0xC09860, H_RIVER, DP_DAWN | DP_DUSK, S_ALL, X_ANY, 2, 240, 24, 0, M_SWIM, 4, "A trout holds still in the current and waits for food to drift by."),
    SPC("Rainbow Trout", C_FISH, U'·', 0xE890B0, H_RIVER, DP_DAWN | DP_DAY, S_ALL, X_ANY, 2, 260, 26, 0, M_SWIM, 4, "A rainbow trout is named for the pink stripe along its side."),
    SPC("Pike", C_FISH, U'·', 0x607838, H_RIVER | H_POND, DP_DAY | DP_DUSK, S_ALL, X_ANY, 3, 700, 30, 0, M_SWIM, 7, "A pike hides in the weeds, then strikes in a flash."),
    SPC("Eel", C_FISH, U'·', 0x4C5848, H_RIVER, DP_DUSK | DP_NIGHT, S_ALL, X_RAIN, 3, 520, 20, 0, M_SWIM, 5, "European eels swim thousands of kilometers to breed in the Sargasso Sea."),
    SPC("Catfish", C_FISH, U'·', 0x706858, H_RIVER | H_POND, DP_DUSK | DP_NIGHT, S_ALL, X_ANY, 3, 400, 14, 0, M_SWIM, 6, "A catfish has taste buds all over its body, even on its whiskers."),
    SPC("Common Carp", C_FISH, U'·', 0xC8A848, H_RIVER | H_POND, DP_ALL, S_ALL, X_ANY, 2, 160, 16, 0, M_SWIM, 6, "Carp can live for decades. Some reach forty years or more."),
    SPC("Largemouth Bass", C_FISH, U'·', 0x58A058, H_RIVER | H_POND, DP_DAWN | DP_DUSK, S_ALL, X_ANY, 3, 480, 28, 0, M_SWIM, 5, "A bass hunts by sight and feels tiny ripples through a line along its side."),
    SPC("Goldfish", C_FISH, U'·', 0xF89828, H_POND, DP_ALL, S_ALL, X_ANY, 1, 60, 16, 0, M_SWIM, 1, "A goldfish remembers things for months, and can learn simple tricks."),
    SPC("Koi", C_FISH, U'·', 0xF86838, H_POND, DP_DAY, S_ALL, X_ANY, 4, 1300, 14, 0, M_SWIM, 5, "Koi can live for decades, and they get used to the person who feeds them."),
    SPC("Bluegill", C_FISH, U'·', 0x4888B8, H_POND, DP_DAY, S_NOWINTER, X_ANY, 1, 70, 20, 0, M_SWIM, 2, "Bluegill fathers dig nests in the shallows and guard them."),
    SPC("Crayfish", C_FISH, U'∩', 0xB04830, H_RIVER | H_POND, DP_DUSK | DP_NIGHT, S_ALL, X_ANY, 2, 110, 12, 0, M_SWIM, 2, "A crayfish zips backward by flicking its tail."),
    SPC("Sardine", C_FISH, U'·', 0xC8D8E8, H_SEA, DP_DAWN | DP_DAY, S_ALL, X_ANY, 1, 40, 34, 0, M_SWIM, 1, "Sardines gather in huge shining schools that confuse hunters."),
    SPC("Mackerel", C_FISH, U'·', 0x3088A8, H_SEA, DP_DAWN | DP_DAY | DP_DUSK, S_ALL, X_ANY, 1, 100, 34, 0, M_SWIM, 3, "A mackerel never stops swimming. Water must keep flowing over its gills."),
    SPC("Pufferfish", C_FISH, U'·', 0xD8C070, H_SEA, DP_DAY, S_WARM | S_AUTUMN, X_ANY, 3, 520, 14, 0, M_SWIM, 4, "A pufferfish gulps water to swell into a ball when it is scared."),
    SPC("Seahorse", C_FISH, U'·', 0xF0B040, H_SEA, DP_DAY, S_WARM, X_ANY, 4, 900, 6, 0, M_SWIM, 2, "A male seahorse carries the eggs in a pouch and gives birth."),
    SPC("Clownfish", C_FISH, U'·', 0xF87020, H_SEA, DP_DAY, S_WARM | S_AUTUMN, X_ANY, 3, 400, 16, 0, M_SWIM, 2, "All clownfish start out male. The biggest in the group turns female."),
    SPC("Ray", C_FISH, U'·', 0x8890A0, H_SEA, DP_DAY | DP_DUSK, S_WARM | S_AUTUMN, X_ANY, 4, 1100, 18, 0, M_SWIM, 6, "A ray flaps its wide fins and seems to fly through the water."),
    SPC("Octopus", C_FISH, U'·', 0xC85850, H_SEA, DP_DUSK | DP_NIGHT, S_ALL, X_ANY, 4, 1300, 14, 0, M_SWIM, 5, "An octopus has three hearts and blue blood."),
    SPC("Jellyfish", C_FISH, U'·', 0xD8A8F0, H_SEA, DP_ALL, S_WARM | S_AUTUMN, X_ANY, 2, 150, 6, 0, M_SWIM, 3, "A jellyfish has no brain, no heart and no bones."),
    SPC("Crab", C_FISH, U'∩', 0xE06040, H_SEA | H_SAND, DP_DAY | DP_DUSK, S_NOWINTER, X_ANY, 1, 90, 12, 0, M_SWIM, 3, "A crab walks sideways because of the way its legs bend."),
    SPC("Flounder", C_FISH, U'·', 0xA89870, H_SEA, DP_DAY, S_ALL, X_ANY, 2, 160, 12, 0, M_SWIM, 3, "A flounder is born with an eye on each side. One eye slowly slides over to the other."),
    SPC("Ocean Sunfish", C_FISH, U'·', 0xA0A8B0, H_SEA, DP_DAY, S_SUMMER | S_AUTUMN, X_ANY, 5, 3000, 8, 0, M_SWIM, 8, "The ocean sunfish is the heaviest bony fish. It lays hundreds of millions of eggs."),
    // ---- magic island creatures, two for each island, they live nowhere else ----
    SPC("Mandarin Fish", C_FISH, U'·', 0x30B8F0, H_SEA, DP_ALL, S_ALL, X_ANY, 5, 2400, 10, 0, M_SWIM, 4, "A mandarin fish wears a slimy coat that smells and tastes awful, so very little tries to eat it."),
    SPC("Blue Tang", C_FISH, U'·', 0x2858E8, H_SEA, DP_ALL, S_ALL, X_ANY, 4, 1500, 22, 0, M_SWIM, 3, "A blue tang has a sharp spine by its tail, like a scalpel. Its whole family is called surgeonfish."),
    SPC("Marine Iguana", C_REPT, U'ł', 0x585860, H_ANY, DP_ALL, S_ALL, X_ANY, 5, 2600, 40, 3, M_SCURRY, 0, "A marine iguana dives into the sea to eat seaweed, then sneezes out the extra salt."),
    SPC("Wekiu Bug", C_BUG, U'·', 0xC04828, H_ANY, DP_ALL, S_ALL, X_ANY, 4, 1900, 30, 2, M_HOP, 0, "The wekiu bug lives high on a cold volcano and eats insects the wind blows up the slope."),
    SPC("Arctic Fox", C_MAM, U'f', 0xF0F4F8, H_ANY, DP_ALL, S_ALL, X_ANY, 5, 3000, 48, 4, M_SCURRY, 0, "An arctic fox grows a thick white coat for winter and turns brown for summer."),
    SPC("Snowy Owl", C_BIRD, U'♪', 0xF4F6FA, H_ANY, DP_ALL, S_ALL, X_ANY, 5, 2800, 24, 5, M_BIRD, 0, "A snowy owl hunts in daylight, because summer on the Arctic tundra has no real night."),
    SPC("Poison Dart Frog", C_AMPH, U'ö', 0x2860F0, H_ANY, DP_ALL, S_ALL, X_ANY, 4, 2200, 28, 3, M_HOP, 0, "A wild poison dart frog gets its poison from the ants and mites it eats. Frogs raised without them are harmless."),
    SPC("Scarlet Macaw", C_BIRD, U'♪', 0xF02820, H_ANY, DP_ALL, S_ALL, X_ANY, 5, 3200, 26, 6, M_BIRD, 0, "Macaws eat clay from river banks. The clay may help them cope with toxins in the seeds they eat."),
    SPC("Fennec Fox", C_MAM, U'F', 0xE8C898, H_ANY, DP_ALL, S_ALL, X_ANY, 5, 3000, 50, 4, M_SCURRY, 0, "A fennec fox has the biggest ears of any fox. They shed heat and hear prey moving under the sand."),
    SPC("Thorny Devil", C_REPT, U'ł', 0xC89038, H_ANY, DP_ALL, S_ALL, X_ANY, 4, 2500, 18, 2, M_SCURRY, 0, "A thorny devil drinks by touching damp sand with its skin. Tiny grooves carry the water to its mouth."),
};
const int NSP = sizeof SP / sizeof SP[0];
_Static_assert(sizeof SP / sizeof SP[0] <= NSP_MAX, "NSP_MAX is too small");

int sp_count(void) { return NSP; }
const Species *item_species(int item) { return item >= 0 && item < NSP ? &SP[item] : NULL; }
int el_item(int z) { return NSP_MAX + z - 1; }

// ---------- the elements ----------
#define EF(sym, name, fact) {sym, name, fact}
const Element EL[118] = {
    EF("H", "Hydrogen", "The lightest and most common element in the universe. Stars burn it."),
    EF("He", "Helium", "Found in the Sun's light before anyone found it on Earth."),
    EF("Li", "Lithium", "A soft metal so light it floats on water. It powers phone batteries."),
    EF("Be", "Beryllium", "Emeralds and aquamarines are both the mineral beryl."),
    EF("B", "Boron", "Borax, used in laundry and glass, is a boron mineral."),
    EF("C", "Carbon", "Diamond and pencil lead are both carbon, packed in different ways."),
    EF("N", "Nitrogen", "About four of every five breaths of air are nitrogen."),
    EF("O", "Oxygen", "Plants and algae make the oxygen we breathe."),
    EF("F", "Fluorine", "The most reactive element. As fluoride it makes teeth stronger."),
    EF("Ne", "Neon", "Glows orange-red in a glass tube when electricity passes through."),
    EF("Na", "Sodium", "A soft metal that fizzes in water. With chlorine it makes table salt."),
    EF("Mg", "Magnesium", "Burns with a blinding white light. Plants need it for chlorophyll."),
    EF("Al", "Aluminium", "Once more precious than gold. Now we make soda cans from it."),
    EF("Si", "Silicon", "Sand is made of it, and so are computer chips."),
    EF("P", "Phosphorus", "Found in your bones and your DNA."),
    EF("S", "Sulfur", "Volcanoes leave yellow crusts of it. Some of its gases smell like rotten eggs."),
    EF("Cl", "Chlorine", "Keeps pools clean. With sodium it makes table salt."),
    EF("Ar", "Argon", "The third most common gas in the air. Its name means lazy."),
    EF("K", "Potassium", "Bananas have it, and so do you. It helps your nerves send signals."),
    EF("Ca", "Calcium", "Builds bones and teeth. Shells and chalk are made of it too."),
    EF("Sc", "Scandium", "Mendeleev predicted it before anyone found it."),
    EF("Ti", "Titanium", "As strong as steel but much lighter. Used in bikes and hip joints."),
    EF("V", "Vanadium", "Named for Vanadis, a Norse goddess. It makes steel tougher."),
    EF("Cr", "Chromium", "Makes steel stainless and gives rubies their red."),
    EF("Mn", "Manganese", "Adds toughness to steel. Lumps of it lie on the deep sea floor."),
    EF("Fe", "Iron", "Your blood is red because of iron. Earth's core is mostly iron and nickel."),
    EF("Co", "Cobalt", "Gives blue glass and pottery its deep blue."),
    EF("Ni", "Nickel", "Used in coins. Earth's core holds a lot of it."),
    EF("Cu", "Copper", "Carries electricity well. Statues turn green as it weathers."),
    EF("Zn", "Zinc", "Coats steel to stop rust. Your body needs a little to heal."),
    EF("Ga", "Gallium", "A metal that melts in your hand."),
    EF("Ge", "Germanium", "Another element Mendeleev predicted. Early transistors were made of it."),
    EF("As", "Arsenic", "Famous as a poison. Some rocks hold it naturally."),
    EF("Se", "Selenium", "Named for the Moon. Brazil nuts are rich in it."),
    EF("Br", "Bromine", "One of only two elements that are liquid at room temperature."),
    EF("Kr", "Krypton", "Its name means hidden. The meter was once defined by its light."),
    EF("Rb", "Rubidium", "Named for the ruby red lines in its light."),
    EF("Sr", "Strontium", "Burns bright red in fireworks."),
    EF("Y", "Yttrium", "Named for Ytterby, a Swedish village that named four elements."),
    EF("Zr", "Zirconium", "Cubic zirconia is a diamond lookalike made from its oxide."),
    EF("Nb", "Niobium", "Named for Niobe. It makes superconducting magnets for MRI scanners."),
    EF("Mo", "Molybdenum", "Keeps steel strong in high heat. Its name means lead-like."),
    EF("Tc", "Technetium", "The first element made by people. It has no stable form."),
    EF("Ru", "Ruthenium", "A rare, hard metal named for Russia."),
    EF("Rh", "Rhodium", "Rarer and pricier than gold. It cleans car exhaust."),
    EF("Pd", "Palladium", "Named for the asteroid Pallas. It also cleans car exhaust."),
    EF("Ag", "Silver", "Carries electricity better than any other metal."),
    EF("Cd", "Cadmium", "A soft metal once common in batteries. It is toxic, so we use less."),
    EF("In", "Indium", "Makes the see-through coating on touch screens."),
    EF("Sn", "Tin", "Bending a tin bar makes a crackling cry."),
    EF("Sb", "Antimony", "Its sulfide was an ancient eye makeup."),
    EF("Te", "Tellurium", "Named for Earth. A tiny taste makes your breath smell like garlic."),
    EF("I", "Iodine", "Your thyroid needs it. Its vapor is violet."),
    EF("Xe", "Xenon", "A glowing gas used in car headlights and camera flashes."),
    EF("Cs", "Cesium", "Atomic clocks tick by it. A second is defined by cesium."),
    EF("Ba", "Barium", "A barium drink lets doctors see your stomach on an X-ray."),
    EF("La", "Lanthanum", "Its name means hidden. Used in camera lenses."),
    EF("Ce", "Cerium", "Lighter flints are made of it. Struck, it throws sparks."),
    EF("Pr", "Praseodymium", "Gives some glass and gems a yellow-green tint."),
    EF("Nd", "Neodymium", "Makes the strongest magnets, found in headphones and wind turbines."),
    EF("Pm", "Promethium", "Named for Prometheus. It glows faintly, and was used on old watch dials."),
    EF("Sm", "Samarium", "Used in strong magnets that keep working when hot."),
    EF("Eu", "Europium", "Makes the red in old TV screens and glows under UV light."),
    EF("Gd", "Gadolinium", "Helps MRI scans show more detail."),
    EF("Tb", "Terbium", "Gives green light in lamps and screens."),
    EF("Dy", "Dysprosium", "Its name means hard to get. It keeps magnets strong when hot."),
    EF("Ho", "Holmium", "Named for Stockholm. It has the strongest magnetism of any element."),
    EF("Er", "Erbium", "Helps fiber optic cables carry signals far."),
    EF("Tm", "Thulium", "One of the rarest of the rare earths. Named for Thule."),
    EF("Yb", "Ytterbium", "Named for Ytterby too. Used in very precise clocks."),
    EF("Lu", "Lutetium", "Named for Paris, which was called Lutetia long ago."),
    EF("Hf", "Hafnium", "Named for Copenhagen, Hafnia in Latin. Used in computer chips."),
    EF("Ta", "Tantalum", "Lives in tiny parts inside your phone."),
    EF("W", "Tungsten", "Has the highest melting point of any metal. Light bulb wires use it."),
    EF("Re", "Rhenium", "Named for the river Rhine. One of the last stable elements found."),
    EF("Os", "Osmium", "The densest natural element. A small cube is very heavy."),
    EF("Ir", "Iridium", "A thin layer of it in rock marks the asteroid that ended the dinosaurs."),
    EF("Pt", "Platinum", "Never tarnishes. Used in jewelry and car exhaust cleaners."),
    EF("Au", "Gold", "So soft you can hammer it thinner than a leaf. It never rusts."),
    EF("Hg", "Mercury", "A metal that is liquid at room temperature. Old thermometers used it."),
    EF("Tl", "Thallium", "Its name means green twig, from the green line in its light."),
    EF("Pb", "Lead", "Heavy and soft. Its symbol Pb comes from the Latin word plumbum."),
    EF("Bi", "Bismuth", "Grows rainbow crystals shaped like stairs."),
    EF("Po", "Polonium", "Found by Marie Curie and named for her homeland, Poland."),
    EF("At", "Astatine", "The rarest element in Earth's crust. Hardly any exists at one time."),
    EF("Rn", "Radon", "A heavy radioactive gas that seeps out of some rocks."),
    EF("Fr", "Francium", "Named for France. It is so rare and so short lived that nobody has seen a lump."),
    EF("Ra", "Radium", "Marie Curie found it. It glowed, so it was once painted on watch dials."),
    EF("Ac", "Actinium", "Glows blue in the dark."),
    EF("Th", "Thorium", "Named for Thor. A possible fuel for future reactors."),
    EF("Pa", "Protactinium", "Very rare. Its name means before actinium."),
    EF("U", "Uranium", "Fuel for nuclear power. One small pellet holds as much energy as a ton of coal."),
    EF("Np", "Neptunium", "Named for the planet Neptune, next after Uranus."),
    EF("Pu", "Plutonium", "Named for Pluto. Its heat powers some space probes."),
    EF("Am", "Americium", "Named for the Americas. A speck sits inside many smoke detectors."),
    EF("Cm", "Curium", "Named for Marie and Pierre Curie."),
    EF("Bk", "Berkelium", "Named for Berkeley, California, where it was first made."),
    EF("Cf", "Californium", "Named for California. A speck of it costs a fortune."),
    EF("Es", "Einsteinium", "Named for Albert Einstein. First found in the fallout of a bomb test."),
    EF("Fm", "Fermium", "Named for Enrico Fermi, who built the first nuclear reactor."),
    EF("Md", "Mendelevium", "Named for Mendeleev, who made the periodic table."),
    EF("No", "Nobelium", "Named for Alfred Nobel, who started the Nobel Prizes."),
    EF("Lr", "Lawrencium", "Named for Ernest Lawrence, who built the cyclotron."),
    EF("Rf", "Rutherfordium", "Named for Ernest Rutherford, who found the nucleus of the atom."),
    EF("Db", "Dubnium", "Named for Dubna, the Russian town where it was made."),
    EF("Sg", "Seaborgium", "Named for Glenn Seaborg while he was still alive."),
    EF("Bh", "Bohrium", "Named for Niels Bohr, who pictured the atom as a tiny solar system."),
    EF("Hs", "Hassium", "Named for Hesse, a German state."),
    EF("Mt", "Meitnerium", "Named for Lise Meitner, who helped explain nuclear fission."),
    EF("Ds", "Darmstadtium", "Named for the German city Darmstadt."),
    EF("Rg", "Roentgenium", "Named for Wilhelm Roentgen, who discovered X-rays."),
    EF("Cn", "Copernicium", "Named for Nicolaus Copernicus, who put the Sun in the middle."),
    EF("Nh", "Nihonium", "Named for Japan, which is Nihon in Japanese."),
    EF("Fl", "Flerovium", "Named for the Flerov laboratory in Russia."),
    EF("Mc", "Moscovium", "Named for Moscow."),
    EF("Lv", "Livermorium", "Named for Livermore Laboratory in California."),
    EF("Ts", "Tennessine", "Named for Tennessee."),
    EF("Og", "Oganesson", "Named for Yuri Oganessian. The heaviest element so far."),
};
// tier by atomic number, 1 common to 5 very rare
static int el_tier(int z) {
    static const uint8_t tier[119] = {0,
        1, 2, 2, 3, 2, 1, 1, 1, 3, 2,           // 1 to 10
        1, 1, 1, 1, 2, 1, 2, 2,                 // 11 to 18
        1, 1, 3, 2, 3, 2, 2, 1, 2, 2, 1, 1,     // 19 to 30
        3, 3, 3, 3, 3, 3,                       // 31 to 36
        3, 3, 3, 2, 3, 3, 5, 4, 5, 4, 3, 3, 4, 2, 3, 4, 3, 4,   // 37 to 54
        4, 2, 3, 3, 4, 3, 5, 4, 4, 4, 4, 4, 4, 4, 5, 4, 5,      // 55 to 71
        4, 4, 3, 5, 5, 5, 4, 4, 3, 4, 2, 3, 5, 5, 4,            // 72 to 86
        5, 5, 5, 4, 5, 4, 5, 5, 5,                              // 87 to 95
        5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5};   // 96 to 118
    return z >= 1 && z <= 118 ? tier[z] : 1;
}
int el_cat(int z) {
    if (z == 1 || z == 6 || z == 7 || z == 8 || z == 15 || z == 16 || z == 34) return 5;           // other nonmetal
    if (z == 2 || z == 10 || z == 18 || z == 36 || z == 54 || z == 86 || z == 118) return 7;      // noble gas
    if (z == 3 || z == 11 || z == 19 || z == 37 || z == 55 || z == 87) return 0;                  // alkali metal
    if (z == 4 || z == 12 || z == 20 || z == 38 || z == 56 || z == 88) return 1;                  // alkaline earth
    if (z == 9 || z == 17 || z == 35 || z == 53 || z == 85 || z == 117) return 6;                 // halogen
    if (z == 5 || z == 14 || z == 32 || z == 33 || z == 51 || z == 52) return 4;                  // metalloid
    if (z >= 57 && z <= 71) return 8;
    if (z >= 89 && z <= 103) return 9;
    if (z == 13 || z == 31 || z == 49 || z == 50 || z == 81 || z == 82 || z == 83 || z == 84 || z == 113 || z == 114 || z == 115 || z == 116) return 3;
    if (z >= 109 && z <= 118) return 10;
    return 2;                                                                                      // transition metal
}
void el_pos(int z, int *row, int *col) {
    if (z == 1) { *row = 1; *col = 1; }
    else if (z == 2) { *row = 1; *col = 18; }
    else if (z <= 4) { *row = 2; *col = z - 2; }
    else if (z <= 10) { *row = 2; *col = z + 8; }
    else if (z <= 12) { *row = 3; *col = z - 10; }
    else if (z <= 18) { *row = 3; *col = z; }
    else if (z <= 36) { *row = 4; *col = z - 18; }
    else if (z <= 54) { *row = 5; *col = z - 36; }
    else if (z <= 56) { *row = 6; *col = z - 54; }
    else if (z <= 71) { *row = 9; *col = z - 54; }
    else if (z <= 86) { *row = 6; *col = z - 68; }
    else if (z <= 88) { *row = 7; *col = z - 86; }
    else if (z <= 103) { *row = 10; *col = z - 86; }
    else { *row = 7; *col = z - 100; }
}
const char *const ELCAT[] = {"alkali metal", "alkaline earth metal", "transition metal", "post-transition metal", "metalloid", "nonmetal", "halogen", "noble gas", "lanthanide", "actinide", "superheavy, made in a lab"};
const uint16_t ELCOL[] = {HEX(0xF07858), HEX(0xF0B050), HEX(0x78A8F0), HEX(0x80C8B8), HEX(0xB8D860), HEX(0x70E070), HEX(0xE8E060), HEX(0xC090F0), HEX(0xF080C0), HEX(0xD070A0), HEX(0xA0A0A8)};

static const uint16_t TIER_PRICE[6] = {0, 18, 70, 210, 620, 2200};
static const uint16_t TIER_SPREAD[6] = {0, 20, 50, 130, 380, 1800};

int item_price(int item) {
    if (item >= 0 && item < NSP) return SP[item].price;
    int z = item - NSP_MAX + 1;
    if (z < 1 || z > 118) return 0;
    int t = el_tier(z);
    return TIER_PRICE[t] + (int)((z * 37u) % TIER_SPREAD[t]);
}
int el_tier_of(int z) { return el_tier(z); }
const char *item_name(int item, char *buf, size_t cap) {
    if (item >= 0 && item < NSP) return SP[item].name;
    int z = item - NSP_MAX + 1;
    if (z < 1 || z > 118) return "?";
    snprintf(buf, cap, "%s (%s)", EL[z - 1].name, EL[z - 1].sym);
    return buf;
}
const char *item_fact(int item) {
    if (item >= 0 && item < NSP) return SP[item].fact;
    int z = item - NSP_MAX + 1;
    return z >= 1 && z <= 118 ? EL[z - 1].fact : "";
}
int item_cat(int item) { return item >= 0 && item < NSP ? SP[item].cat : 6; }

// ---------- facts the villagers tell ----------
const char *const TOPICS[] = {"Astronomy", "Rocks", "Plants", "Weather", "Ocean", "Bugs", "Birds", "Mammals", "Chemistry", "The Body", "Reptiles and Frogs"};
const int NTOPICS = sizeof TOPICS / sizeof TOPICS[0];
#define F(t, s) {TOPICS[t], s}
const Fact FACTS[] = {
    F(0, "The Sun holds more than 99 percent of all the mass in our solar system."),
    F(0, "Light from the Sun takes about eight minutes to reach Earth."),
    F(0, "A day on Venus is longer than its year."),
    F(0, "The Moon drifts away from Earth by about four centimeters every year."),
    F(0, "Saturn is so light for its size that it would float in a big enough bathtub."),
    F(0, "Stars twinkle because air bends their light. Planets twinkle much less."),
    F(0, "The Milky Way is our galaxy. From inside, it looks like a pale river across the sky."),
    F(0, "A full Moon rises about when the Sun sets, and sets about when the Sun rises."),
    F(0, "Jupiter's Great Red Spot is a storm bigger than Earth."),
    F(0, "A shooting star is a speck of dust, often smaller than a grain of rice, burning up in the air."),
    F(0, "The same side of the Moon always faces us."),
    F(0, "Mars looks red because its dust is rusty. It is full of iron oxide."),
    F(1, "Mountains grow when pieces of Earth's crust push together, very slowly."),
    F(1, "Under the crust, Earth's mantle is hot rock that flows like thick tar over long times."),
    F(1, "Diamonds form deep underground and are carried up by ancient volcanic eruptions."),
    F(1, "A fossil forms when minerals slowly replace the bones and shells buried in mud."),
    F(1, "Beach sand is often tiny bits of worn rock and broken shell."),
    F(1, "Granite cooled slowly underground. Basalt cooled fast on the surface."),
    F(1, "Stalactites hang from a cave roof. Stalagmites grow up from the floor."),
    F(1, "Rocks get recycled. They melt, cool, wear away and get pressed into new rock."),
    F(1, "Earth's plates move about as fast as your fingernails grow."),
    F(1, "Pumice is a volcanic rock so full of bubbles that it floats."),
    F(2, "Fungus threads in the soil link tree roots, and can pass sugar between trees."),
    F(2, "A sunflower head is made of hundreds of tiny flowers."),
    F(2, "Leaves turn orange in fall because the green fades and shows the colors that were hiding."),
    F(2, "Bamboo is a grass. Some kinds grow almost a meter in a day."),
    F(2, "Tree rings show a tree's age. Wide rings mean good years."),
    F(2, "Many pine cones open in dry air to let seeds out, and close up when it is wet."),
    F(2, "Plants breathe through tiny holes in their leaves called stomata."),
    F(2, "A banana plant is not a tree. It is a giant herb."),
    F(2, "Moss has no real roots. It soaks up water through its leaves."),
    F(2, "Ferns make spores instead of seeds, and they grew here before the dinosaurs."),
    F(3, "Every snowflake has six sides, because of how water molecules link up."),
    F(3, "Lightning is hotter than the surface of the Sun."),
    F(3, "Thunder is the sound of air blasted outward by lightning. Count the seconds to guess how far."),
    F(3, "A rainbow is really a full circle. From the ground we usually see only the top arc."),
    F(3, "Sunsets look red because the low Sun's light crosses so much air that the blue is scattered away."),
    F(3, "A single cloud can weigh as much as many elephants and still float."),
    F(3, "Fog is a cloud that touches the ground."),
    F(3, "Raindrops are not tear shaped. Big ones flatten like little buns."),
    F(3, "Wind is air moving from high pressure toward low pressure."),
    F(3, "Petrichor is the name for the smell of rain on dry ground."),
    F(4, "About half the oxygen we breathe is made by tiny plants and algae in the sea."),
    F(4, "Whales are mammals. They breathe air and feed their young with milk."),
    F(4, "Most of the deep sea floor has never been seen by people."),
    F(4, "Tides come from the pull of the Moon on the water."),
    F(4, "Coral looks like rock, but it is made by tiny animals called polyps."),
    F(4, "Sea otters hold hands when they sleep so they do not drift apart."),
    F(4, "Some deep sea fish make their own light to find food and friends."),
    F(4, "The sea is salty because rivers carry salts from rocks into it."),
    F(4, "Sharks are older than trees."),
    F(4, "An octopus can squeeze through any gap bigger than its beak."),
    F(5, "An insect has six legs and three body parts: head, middle and tail end."),
    F(5, "An ant can lift many times its own weight, and talks with scent trails."),
    F(5, "A caterpillar changes into a butterfly inside a chrysalis, almost melting to do it."),
    F(5, "Honey bees dance to tell their friends where the flowers are."),
    F(5, "A cricket's ears are on its front legs."),
    F(5, "A dragonfly can fly in any direction, even backward."),
    F(5, "About one in four known animal species is a beetle."),
    F(5, "Some termites build mounds with built-in air conditioning."),
    F(5, "Each kind of firefly flashes its own pattern to find its own kind."),
    F(5, "Spider silk is stronger than steel of the same thickness."),
    F(6, "Birds are living dinosaurs."),
    F(6, "An owl's soft feathers make its flight almost silent."),
    F(6, "Some crows make tools from sticks to pull snacks out of holes."),
    F(6, "A woodpecker's long tongue wraps around its skull like a cushion."),
    F(6, "Geese fly in a V so each bird gets a lift from the one ahead."),
    F(6, "Hummingbirds are the only birds that can fly backward."),
    F(6, "A swift can stay in the air for months without landing."),
    F(6, "Ravens and crows can copy human words."),
    F(6, "A penguin is a bird that flies underwater."),
    F(6, "A bird's bones are hollow and light, with air sacs inside."),
    F(7, "A mammal has hair or fur, is warm blooded, and feeds its young with milk."),
    F(7, "Bats are the only mammals that can truly fly."),
    F(7, "A platypus is a mammal that lays eggs. Echidnas do too."),
    F(7, "Elephants can feel rumbles in the ground through their feet."),
    F(7, "A giraffe has the same number of neck bones as you do: seven."),
    F(7, "Sloths move slowly to save energy. Green algae even grow in their fur."),
    F(7, "A wombat's droppings come out shaped like little cubes."),
    F(7, "A sea otter keeps a favorite rock in a skin pocket to crack open shells."),
    F(7, "Bats hang upside down because their legs are made for gripping, not standing."),
    F(7, "Dolphins are mammals. They sleep with half of their brain at a time."),
    F(7, "A mole's front paws turn outward like two little shovels."),
    F(7, "A fox can hear a mouse squeaking under the snow and pounce on it."),
    F(8, "Everything is made of atoms, and the periodic table lists every kind."),
    F(8, "Water is H2O: two hydrogen atoms and one oxygen atom."),
    F(8, "Gold is so unreactive that it can sit in the ground for millions of years untouched."),
    F(8, "Rust is iron joining up with oxygen."),
    F(8, "Noble gases like neon and argon almost never react with anything."),
    F(8, "Dry ice is frozen carbon dioxide. It turns straight into gas."),
    F(8, "The periodic table puts elements that act alike in the same column."),
    F(8, "Table salt is sodium and chlorine joined together. Alone, both are dangerous."),
    F(8, "Soap works because one end of its molecules grabs water and the other grabs grease."),
    F(8, "Almost all of an atom is empty space."),
    F(9, "Your bones are alive. They grow, mend and make blood cells."),
    F(9, "Your stomach grows a new lining every few days so its own acid does not eat it."),
    F(9, "Your heart beats about a hundred thousand times a day."),
    F(9, "Your skin is the biggest organ you have."),
    F(9, "Your eyes see everything upside down, and your brain flips it right side up."),
    F(9, "Every fingerprint is different, even between twins."),
    F(9, "The smallest bones in your body are inside your ears."),
    F(9, "You blink about fifteen to twenty times a minute."),
    F(9, "You have more than six hundred muscles."),
    F(9, "While you sleep, your brain washes away waste."),
    F(10, "Frogs soak up water through their skin, so they do not need to drink."),
    F(10, "A snake smells by flicking its tongue to taste the air."),
    F(10, "A chameleon's eyes can look in two different directions at once."),
    F(10, "A turtle's shell is part of its skeleton, grown from its ribs and backbone."),
    F(10, "Lizards and snakes warm up by basking in the sun."),
    F(10, "Some frogs have webbed feet that let them glide from tree to tree."),
    F(10, "Poison dart frogs get their poison from the bugs they eat."),
    F(10, "Many amphibians breathe through their skin."),
    F(10, "A snake's jaw halves are joined by stretchy skin, so it can swallow big meals."),
    F(10, "A tadpole breathes with gills. A frog breathes with lungs and skin."),
};
const int NFACTS = sizeof FACTS / sizeof FACTS[0];

// ---------- villagers ----------
// The mole (always first) and the shopkeeper (always second) are picked by hand, the rest by the town's seed.
const VSpecies VSP[] = {
    {"Mole", U'M', HEX(0x907050), "dig it"},
    {"Aardvark", U'A', HEX(0xC0A090), "ahem"},
    {"Fox", U'F', HEX(0xF08030), "yip"},
    {"Otter", U'O', HEX(0xA08060), "splash"},
    {"Badger", U'B', HEX(0xD8D8E0), "oof"},
    {"Hedgehog", U'H', HEX(0xB09070), "prickle"},
    {"Red Panda", U'P', HEX(0xD05830), "chirp"},
    {"Sloth", U'S', HEX(0xB0A880), "slooow"},
    {"Capybara", U'C', HEX(0xC09860), "chill"},
    {"Raccoon", U'R', HEX(0xA0A0A8), "heh"},
    {"Wolf", U'W', HEX(0x98A0B8), "awoo"},
    {"Koala", U'K', HEX(0xB0B0B8), "mmm"},
    {"Lynx", U'L', HEX(0xE0C088), "purr"},
    {"Deer", U'D', HEX(0xD0A868), "hoof"},
    {"Goat", U'G', HEX(0xF0F0E8), "meh"},
    {"Armadillo", U'N', HEX(0xC0A8A0), "roll"},
    {"Quokka", U'Q', HEX(0xE0B878), "smile"},
};
const int NVSP = sizeof VSP / sizeof VSP[0];
const char *const VNAMES[] = {"Pip", "Moss", "Fern", "Bramble", "Clover", "Tansy", "Juniper", "Pebble", "Sorrel", "Hazel", "Maple", "Thistle", "Nettle", "Willow", "Rowan",
    "Basil", "Cedar", "Dill", "Elder", "Flint", "Gus", "Ivy", "Kip", "Lark", "Mabel", "Nutmeg", "Olive", "Poppy", "Quill", "Rusty", "Sage", "Tuck", "Umber", "Violet", "Yarrow",
    "Zinnia", "Biscuit", "Dot", "Fig", "Gumbo", "Honey", "Indigo", "Jasper", "Kelp", "Lumen", "Mochi", "Nimbus", "Pixel", "Quartz", "Ripple", "Sprout", "Truffle", "Vesper",
    "Walnut", "Zephyr", "Ash", "Bean", "Clementine", "Doodle", "Ember", "Fennel", "Ginger"};
const int NVNAMES = sizeof VNAMES / sizeof VNAMES[0];
const char *const PERS_NAME[] = {"Peppy", "Mellow", "Snooty", "Nerdy"};

static const char *const GREET[4][4][2] = {
    // peppy: dawn, day, dusk, night
    {{"Wow, you are up early! I love the morning!", "Good morning! What a fresh start!"},
     {"Hi hi hi! Isn't today great?", "Hey! You came by! Yay!"},
     {"The sky is so pretty right now! Look!", "Evening already? Time flies!"},
     {"Still up? Me too! Let's stay up all night!", "It's late, but I can't sleep!"}},
    // mellow
    {{"Mm. Morning. Nice and quiet.", "Oh. Good morning. Take it slow."},
     {"Hey there. Nice day to wander.", "Oh, hi. No rush today."},
     {"Ah, the light is going soft.", "Evening. Time to wind down."},
     {"Oh... hello. Night's a good time to think.", "Mm. Late. But peaceful."}},
    // snooty
    {{"You are up at this hour? How uncommon.", "Hmph. Morning. I was here first."},
     {"Oh. It's you. Do try not to trample things.", "Yes? I'm rather busy being fabulous."},
     {"The sunset is nice, but I have seen better.", "Evening. Do keep your net away from me."},
     {"At this hour? How rude of you to visit.", "It is quite late for a stroll, darling."}},
    // nerdy
    {{"Good morning! Did you know the light is bluer at dawn?", "Dawn! I have been taking notes since five."},
     {"Hello! I was just counting clouds.", "Ah, a visitor! Good timing, I have a theory."},
     {"Dusk! The best time to spot bats, by the way.", "The Sun is low. Perfect for measuring shadows!"},
     {"Shh, I am counting stars. I'm at 412.", "Night! My telescope is out, if you want a look."}},
};
const char *greeting(int pers, int daypart, int wx, bool first, char *buf, size_t cap) {
    int dp = daypart == DP_DAWN ? 0 : daypart == DP_DAY ? 1 : daypart == DP_DUSK ? 2 : 3;
    static const char *const RAIN[4] = {"Rain! Rain! I love puddles!", "Rain on the leaves. Lovely sound, if you could hear it.", "Ugh. My fur. Do not look at me.", "Did you know raindrops fall about as fast as a bike rides?"};
    static const char *const SNOW[4] = {"Snow! Let's make a snow-thing!", "Mm. Snow. So soft and quiet.", "It is cold. I blame you.", "Each snowflake is a tiny six sided crystal. Amazing."};
    (void)first;
    if ((wx == WX_RAIN || wx == WX_STORM) && (rnd() & 1)) { snprintf(buf, cap, "%s", RAIN[pers]); return buf; }
    if (wx == WX_SNOW && (rnd() & 1)) { snprintf(buf, cap, "%s", SNOW[pers]); return buf; }
    snprintf(buf, cap, "%s", GREET[pers][dp][rnd() & 1]);
    return buf;
}
