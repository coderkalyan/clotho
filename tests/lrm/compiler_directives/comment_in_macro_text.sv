// A comment is not part of the macro text (22.5.1). Comment characters in a
// string literal do not start a comment.
`define FIVE 5 // five
`define THREE 1 /* one */ + 2
`define PATH "a//b"
module t;
  initial begin
    $display("%0d", `FIVE + `THREE);
    $display(`PATH);
  end
endmodule
