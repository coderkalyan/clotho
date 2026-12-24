// A chandle cannot be assigned to a variable of another type.
module top;
  chandle c;
  longint i;
  initial begin
    i = c;
    $display("done");
  end
endmodule
