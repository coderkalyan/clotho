// 11.10.2: the zeros that pad a string stored in a vector take part in a
// concatenation, so the joined string differs from the literal.
module t;
  bit [8*10:1] s1, s2;
  initial begin
    s1 = "Hello";
    s2 = " world!";
    $display("s1 alone %b", s1 == "Hello");
    $display("joined %h", {s1, s2});
    $display("equal %b", {s1, s2} == "Hello world!");
  end
endmodule
