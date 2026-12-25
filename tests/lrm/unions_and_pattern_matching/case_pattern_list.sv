module test;
  typedef union tagged packed { void Idle; void Busy; int Done; } u_t;
  u_t v = tagged Idle;
  initial begin
    case (v) matches tagged Idle, tagged Busy : $display("match"); endcase
  end
endmodule
