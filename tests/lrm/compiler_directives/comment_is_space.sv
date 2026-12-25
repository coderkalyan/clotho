// A comment removed from macro text still separates the words beside it (22.5.1,
// 5.2). Between two `" it leaves one space.
`define DECLARE int/* type */v = 5
`define TEXT `"a/* comment */b`"
module t;
  `DECLARE;
  initial begin
    $display("%0d", v);
    $display(`TEXT);
  end
endmodule
