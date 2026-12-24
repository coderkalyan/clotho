// 25.5: "interface.modport_name" in a module header accepts any interface that
// has a modport of that name, and each instance uses the one it is connected to.
interface narrow;
  logic [3:0] v = 4'h5;
  modport mp (input v);
endinterface

interface wide;
  logic [15:0] v = 16'hbeef;
  modport mp (input v);
endinterface

module show (interface.mp p);
  string got;
  initial #1 got = $sformatf("%h", p.v);
endmodule

module top;
  narrow n();
  wide w();
  show u1(.p(n));
  show u2(.p(w));
  initial begin
    #2 $display("narrow: %s", u1.got);
    $display("wide: %s", u2.got);
  end
endmodule
