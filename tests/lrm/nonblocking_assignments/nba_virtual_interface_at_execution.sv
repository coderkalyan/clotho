// 10.4.2: a virtual interface in the target is evaluated when the statement
// executes; the update goes to the instance it referred to then.
interface bus_if;
  logic [3:0] d;
endinterface

module top;
  bus_if one ();
  bus_if two ();
  virtual bus_if v;

  initial begin
    one.d = 4'h0;
    two.d = 4'h0;
    v = one;
    v.d <= 4'h5;
    v = two;
    #1 $display("one=%h two=%h", one.d, two.d);
  end
endmodule
