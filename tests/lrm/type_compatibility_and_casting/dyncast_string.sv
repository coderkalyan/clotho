// $cast converts between int and string; a string of another length than four does not fit an int.
module top;
  int i;
  string s;
  int ok;
  initial begin
    s = "ABCD";
    ok = $cast(i, s);
    $display("four %0d %h", ok, i);
    s = "AB";
    ok = $cast(i, s);
    $display("two %0d %h", ok, i);
    i = 32'h45464748;
    ok = $cast(s, i);
    $display("back %0d %s", ok, s);
  end
endmodule
