// 6.8: the data type and its range apply to every name of a declaration;
// unpacked dimensions and initializers belong to one name.
module top;
  logic [4:0] a, b = 5'h1e, c [0:1];
  shortint    s1, s2 [0:9];
  initial begin
    a = '1;
    c[1] = '1;
    s1 = '1;
    s2[9] = '1;
    $display("%b %b %b %b", a, b, c[0], c[1]);
    $display("%h %h %h", s1, s2[0], s2[9]);
  end
endmodule
