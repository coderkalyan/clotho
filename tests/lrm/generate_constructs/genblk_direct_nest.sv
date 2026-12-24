// 27.5, 27.6: a directly nested construct shares the outer construct's number and takes none itself.
module top;
  if (1)
    if (1) begin
      initial begin : p
        #1 $display("%m");
      end
    end
  if (1) begin
    initial begin : p
      #2 $display("%m");
    end
  end
endmodule
