// A port cannot be a chandle.
module sub(
  input var chandle c
);
endmodule
module top;
  sub u();
  initial $display("done");
endmodule
