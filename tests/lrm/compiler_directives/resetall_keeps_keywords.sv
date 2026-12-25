// `resetall does not affect the results of `begin_keywords (22.14).
`begin_keywords "1364-2005"
`resetall
module t;
  reg [3:0] logic;
  initial begin
    logic = 5;
    $display("%0d", logic);
  end
endmodule
`end_keywords
