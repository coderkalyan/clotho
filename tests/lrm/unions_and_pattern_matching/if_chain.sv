module test;
  typedef union tagged packed { int A; shortint B; void C; } u_t;
  u_t v;

  task show;
    if (v matches tagged A .x) $display("A %0d", x);
    else if (v matches tagged B .x) $display("B %0d", x);
    else $display("neither");
  endtask

  initial begin
    v = tagged A 70000;
    show;
    v = tagged B (-16'sd5);
    show;
    v = tagged C;
    show;
  end
endmodule
