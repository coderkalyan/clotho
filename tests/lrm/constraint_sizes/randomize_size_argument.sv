// The arguments of randomize() are names of properties. The size of an array is
// not a property, although a constraint can make it random.
module top;
  class C;
    rand bit [7:0] d[];
    constraint c { d.size() == 2; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize(d.size());
    $display("ok=%0d", ok);
  end
endmodule
