// 6.19: any integer atom type may be the base; it sets the width and the state count.
module top;
  enum byte     {A} a;
  enum shortint {B} b;
  enum int      {C} c;
  enum longint  {D} d;
  enum integer  {E} e;
  enum time     {F} f;
  initial begin
    $display("byte %h", a);
    $display("shortint %h", b);
    $display("int %h", c);
    $display("longint %h", d);
    $display("integer %h", e);
    $display("time %h", f);
  end
endmodule
