module top;
  int r;
  initial begin
    r = $random(5);
    $display("done");
  end
endmodule
