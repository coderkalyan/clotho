// Ruling on 20.6.2: the size of an object includes that of the object of a member handle, and an object of an
// interface class has none.
module top;
  interface class Shape; endclass
  class O; byte x; Shape i; endclass
  O o;
  initial begin
    o = new;
    $display("%0d", $bits(o));
  end
endmodule
