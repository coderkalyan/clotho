// 25.5.4: the expression belongs to the interface instance that is connected, so
// it uses that instance's parameters and variables.
interface bus #(parameter int W = 4);
  logic [W-1:0] r;
  modport mp (input .hi(r[W-1:W/2]));
endinterface

module show (interface.mp p);
  string got;
  initial #1 got = $sformatf("%0d %h", $bits(p.hi), p.hi);
endmodule

module top;
  bus #(8) b8();
  bus #(16) b16();
  show u1(.p(b8));
  show u2(.p(b16));
  initial begin
    b8.r = 8'ha5;
    b16.r = 16'hbeef;
    #2 $display("W=8: %s", u1.got);
    $display("W=16: %s", u2.got);
  end
endmodule
