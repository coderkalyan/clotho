// A packed value goes to an unpacked array of the same size only through a cast.
module top;
  byte u [4];
  int i;
  initial begin
    u = i;
    $display("done");
  end
endmodule
