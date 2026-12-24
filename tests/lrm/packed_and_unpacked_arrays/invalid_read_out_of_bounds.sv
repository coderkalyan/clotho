module top;
  logic [7:0] up [2:5] = '{8'hA2, 8'hA3, 8'hA4, 8'hA5};
  logic [7:0] down [5:2] = '{8'hB5, 8'hB4, 8'hB3, 8'hB2};
  int i;
  initial begin
    $write("up");
    for (i = -1; i <= 7; i++) $write(" %h", up[i]);
    $write("\ndown");
    for (i = -1; i <= 7; i++) $write(" %h", down[i]);
    $display("");
  end
endmodule
