// Macro text takes the place of the usage (22.5.1), so the keywords in effect at
// the usage apply to it (22.14), not those at the definition.
`define DECLARE reg [3:0] logic
`begin_keywords "1364-2001"
module t;
  `DECLARE;
  initial begin
    logic = 5;
    $display("%0d", logic);
  end
endmodule
`end_keywords
