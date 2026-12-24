// `begin_keywords changes only which words are reserved (22.14). Tokens and
// semantics that need no newer keyword stay available.
`begin_keywords "1364-1995"
module t;
  reg [3:0] r;
  integer i;
  initial begin
    r = '1;
    i = 5;
    i++;
    i += 2;
    $display("%0d %0d", r, i);
  end
endmodule
`end_keywords
