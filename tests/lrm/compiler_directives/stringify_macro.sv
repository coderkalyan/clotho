// Between two `" an embedded macro is expanded, whether the text or an actual
// argument holds it (22.5.1).
`define WHO me
`define GREET `"hi `WHO`"
`define NAME(x) `"<x>`"
module t;
  initial begin
    $display(`GREET);
    $display(`NAME(`WHO));
  end
endmodule
