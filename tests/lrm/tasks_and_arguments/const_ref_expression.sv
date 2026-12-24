module top;
  logic [7:0] w = 8'd5;
  task automatic show(const ref logic [7:0] r);
    logic [7:0] n;
    n = r + 8'd1;
    $display("r=%0d n=%0d", r, n);
  endtask
  initial show(w + 8'd1);
endmodule
