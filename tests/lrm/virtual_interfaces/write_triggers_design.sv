// A write through a handle is a change of the signal for everything that reads it.
interface bus;
  logic x = 0;
endinterface

module user (bus p, output logic y, output wire z);
  always_comb y = ~p.x;
  assign z = p.x;
endmodule

module top;
  logic y;
  wire z;
  bus b();
  user u(b, y, z);
  virtual bus v;

  initial begin
    v = b;
    #1 $display("%b %b", y, z);
    v.x = 1;
    #1 $display("%b %b", y, z);
  end
endmodule
