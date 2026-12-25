module test;
  bit one = 1'b1;
  bit zero = 1'b0;
  bit [1:0] two = 2'b10;
  bit [1:0] low = 2'b01;

  initial begin
    if (one || zero &&& zero) $display("or: true");
    else $display("or: false");
    if (two &&& low) $display("vectors: true");
    else $display("vectors: false");
  end
endmodule
