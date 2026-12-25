module test;
  typedef union tagged packed { void Idle; int A; int B; void Done; } u_t;
  u_t v;

  task show;
    case (v) matches
      tagged Idle : $display("Idle");
      tagged A .n : $display("A %0d", n);
      tagged B .n : $display("B %0d", n);
      tagged Done : $display("Done");
    endcase
  endtask

  initial begin
    v = tagged Idle;
    show;
    v = tagged A 5;
    show;
    v = tagged B 5;
    show;
    v = tagged Done;
    show;
  end
endmodule
