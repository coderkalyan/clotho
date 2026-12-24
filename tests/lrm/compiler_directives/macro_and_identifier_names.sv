// Ordinary identifiers may be spelled like compiler directives, and like text
// macros (22.5.1).
`define sig 5
module t;
  int define = 1, line = 2, pragma = 3, undef = 4;
  int sig = 6;
  initial begin
    $display("%0d %0d %0d %0d", define, line, pragma, undef);
    $display("%0d %0d", `sig, sig);
  end
endmodule
