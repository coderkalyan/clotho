// $printtimescale describes the current design element or the one passed to it,
// and prints the full hierarchical name of the instance.
`timescale 10ns / 100ps
module leaf;
  function void show();
    $printtimescale;
  endfunction
endmodule

`timescale 1us / 1ns
module middle;
  leaf c1();
  leaf c2();
endmodule

`timescale 1ms / 1us
module top;
  middle b();
  initial begin
    $printtimescale;
    $printtimescale(b);
    $printtimescale(b.c1);
    b.c1.show();
    b.c2.show();
  end
endmodule
