// 11.10, 11.10.1: concatenation joins string literals, and literals with strings
// stored in vectors, 8 bits per character.
module t;
  bit [8*14:1] v;
  initial begin
    $display("literals %h", {"AB", "C"});
    v = "Hello world";
    $display("stored %h", v);
    v = {v, "!!!"};
    $display("appended %h", v);
  end
endmodule
