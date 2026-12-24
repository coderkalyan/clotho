// 11.4.12.1: each copy keeps the x and z bits of the operand, and copies follow
// each other without a gap past a machine word, whether the operand is narrower
// than one or wider.
module t;
  initial begin
    $display("unknown %b", {4{8'b1x0z1010}});
    $display("narrow %h", {25{8'ha5}});
    $display("narrow unknown %b", {9{8'b1x0z1010}});
    $display("wide %h", {3{66'h2_dead_beef_cafe_f00d}});
  end
endmodule
