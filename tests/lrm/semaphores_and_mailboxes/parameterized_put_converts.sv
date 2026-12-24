// 15.4.9, G.4, a ruling: put() and try_put() of a parameterized mailbox take any
// expression that is assignment compatible with the message type and convert
// it, as for any input argument. Equivalent types are required only by the
// methods with a ref argument.
module top;
  class base;
  endclass

  class derived extends base;
  endclass

  mailbox #(byte) bytes = new;
  mailbox #(real) reals = new;
  mailbox #(base) handles = new;
  int wide = 300, whole = 3;
  derived d = new;
  byte o;
  real r;
  base b;

  initial begin
    bytes.put(5);
    bytes.get(o);
    $display("literal to byte: %0d", o);
    void'(bytes.try_put(wide));
    bytes.get(o);
    $display("int 300 to byte: %0d", o);
    reals.put(whole);
    reals.get(r);
    $display("int to real: %0.2f", r);
    handles.put(d);
    handles.get(b);
    $display("derived handle to base: %0d", b == d);
  end
endmodule
