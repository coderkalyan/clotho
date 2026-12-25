// A chandle has a Boolean value as a condition, but is no operand of a logical operator.
module top;
  chandle c;
  bit none;
  initial begin
    none = !c;
    $display("done");
  end
endmodule
