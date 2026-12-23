module top;
  wire logic [7:0] w = 8'd4;
  task bump(inout logic [7:0] r);
    r = r + 8'd1;
  endtask
  initial begin
    bump(w);
    $display("w=%0d", w);
  end
endmodule
