// `elsif takes a macro expression too, and `ifndef (e) is `ifdef (!(e)) (22.6).
// `elsif may also stand inside a line, as the others may.
`define A
module t;
  initial begin
`ifdef (A && N)
    $display("1 if");
`elsif (!A || N)
    $display("1 first elsif");
`elsif (A || N)
    $display("1 second elsif");
`else
    $display("1 else");
`endif
`ifndef (A && N)
    $display("2 yes");
`else
    $display("2 no");
`endif
`ifndef (A || N)
    $display("3 yes");
`else
    $display("3 no");
`endif
    $display("4 %0d", `ifdef N 1 `elsif A 2 `else 3 `endif + 10);
  end
endmodule
