// $cast as a function reports type-incompatible arguments by returning 0, never by an error.
module top;
  chandle c;
  int i = 9;
  int ok;
  initial begin
    ok = $cast(i, c);
    $display("%0d %0d", ok, i);
  end
endmodule
