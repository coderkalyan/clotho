// 25.3, 25.5, 23.6: a connection can name a modport of one element of an array of
// interface instances.
interface bus;
  logic [7:0] x;
  modport mp (input .v(x));
endinterface

module show (interface p);
  logic [7:0] got;
  initial #1 got = p.v;
endmodule

module top;
  bus arr [0:1] ();
  for (genvar g = 0; g < 2; g++) begin : gen
    show u(.p(arr[g].mp));
  end
  initial begin
    arr[0].x = 8'h10;
    arr[1].x = 8'h21;
    #2 $display("element 0: %h", gen[0].u.got);
    $display("element 1: %h", gen[1].u.got);
  end
endmodule
