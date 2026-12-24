// A chandle compares only with null or another chandle; the integer 0 is neither.
module top;
  chandle c;
  bit same;
  initial begin
    same = c == 0;
    $display("done");
  end
endmodule
