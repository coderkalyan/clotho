// 10.9.2: string is a type key, as in the example of the clause; the default then need not suit
// the string members.
module top;
  struct { int a; string s; } v;
  initial begin
    v = '{default:0, string:"hi"};
    $display("%0d %s", v.a, v.s);
  end
endmodule
