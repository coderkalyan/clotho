// A directive shall not appear in the middle of another directive (22.2). FOO is
// also a task, so the rest of the statement is legal without the directives.
`define FOO
module t;
  task FOO; endtask
  initial begin
    `undef `celldefine FOO
    ;
  end
endmodule
