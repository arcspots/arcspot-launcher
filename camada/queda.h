#pragma once

namespace arc {

// Se o jogo cair, anota no camada.log em que DLL o erro aconteceu. O erro segue normalmente,
// como se a camada não existisse.
void vigiar_quedas();

}  // namespace arc
