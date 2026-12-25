// A chandle takes only null or another chandle; the integer 0 is neither.
module top;
  chandle c;
  initial begin
    c = 0;
    $display("done");
  end
endmodule
