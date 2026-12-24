// 5.9.1: the escape sequences work in triple-quoted strings too, including those
// for " and newline. An escaped quote may stand before the closing ones.
module t;
  logic [39:0] v;
  initial begin
    v = """\n\"\x41\102""";
    $display("all kinds %h", v);
    v = """a\"""";
    $display("quote last %h", v);
  end
endmodule
