// A directive shall be all on one line (22.2), so this `undef has no name. The
// next line is a task call.
`define FOO
module t;
  task FOO; endtask
  initial begin
    `undef
    FOO;
  end
endmodule
