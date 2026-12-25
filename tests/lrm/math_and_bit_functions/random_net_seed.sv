module top;
  wire [31:0] w = 32'd1;
  int r;
  initial begin
    #1;
    r = $random(w);
    $display("done");
  end
endmodule
