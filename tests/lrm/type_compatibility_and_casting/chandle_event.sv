// A chandle cannot be used in an event expression.
module top;
  chandle c;
  initial begin
    @(c);
    $display("done");
  end
endmodule
