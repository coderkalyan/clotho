// 6.19.4, 12.5: members as case items select by value; a value with x is none of them.
module top;
  typedef enum logic [1:0] {IDLE, RUN, DONE} state_t;
  state_t s;
  task show();
    case (s)
      DONE:    $display("%b done", s);
      IDLE:    $display("%b idle", s);
      RUN:     $display("%b run", s);
      default: $display("%b default", s);
    endcase
  endtask
  initial begin
    show();
    s = IDLE; show();
    s = RUN;  show();
    s = DONE; show();
    s = state_t'(2'b0x); show();
  end
endmodule
