// 20.6.1: chandle and event are built-in types with names of their own.
module top;
  chandle c;
  event   e;
  initial begin
    $display("%s", $typename(c));
    $display("%s", $typename(e));
  end
endmodule
