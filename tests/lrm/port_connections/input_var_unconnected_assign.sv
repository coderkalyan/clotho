// An input variable port cannot be assigned, even where nothing is connected to
// it and the assignment would be its only driver.
module child(input var logic p);
  assign p = 1'b1;
endmodule

module top;
  child c(.p());
endmodule
