module test;
  typedef union tagged { int A; string B; } u_t;
  u_t v;

  task show;
    if (v matches tagged A .x) $display("A %0d", x);
    else if (v matches tagged B .x) $display("B %s length %0d", x, x.len());
    else $display("neither");
  endtask

  initial begin
    v = tagged A 5;
    show;
    v = tagged B "five";
    show;
  end
endmodule
