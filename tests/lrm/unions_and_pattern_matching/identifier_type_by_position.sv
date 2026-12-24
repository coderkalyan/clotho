module test;
  typedef union tagged packed { byte B; logic [3:0] L; } u_t;
  u_t v;
  longint w;

  task show;
    case (v) matches
      tagged B .x : begin
        w = x;
        $display("byte %0d size %0d widened %0d", x, $bits(x), w);
      end
      tagged L .x : $display("logic %b size %0d", x, $bits(x));
    endcase
  endtask

  initial begin
    v = tagged B (-8'sd1);
    show;
    v = tagged L 4'b1x0z;
    show;
  end
endmodule
