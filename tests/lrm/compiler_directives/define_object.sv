// The text of a macro without arguments is substituted as is (22.5.1).
`define WIDTH 8
`define SUM 3 + 4
module t;
  logic [1:`WIDTH] data;
  initial begin
    $display("%0d", $bits(data));
    $display("%0d", `SUM * 2);
  end
endmodule
