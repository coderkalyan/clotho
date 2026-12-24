// 3.12.1, 26.2: a package may use a name imported into $unit; only items defined there are banned.
package p;
  int x = 1;
endpackage

import p::*;

package q;
  function int get();
    return x;
  endfunction
endpackage

module top;
  initial $display("get %0d", q::get());
endmodule
