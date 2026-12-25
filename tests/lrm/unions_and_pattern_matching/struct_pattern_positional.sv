module test;
  typedef struct packed { bit [4:0] reg1, reg2, regd; } add_t;
  add_t s;

  task show;
    case (s) matches
      '{.*, .*, 5'd0}  : $display("discard");
      '{5'd1, .b, .d}  : $display("reg1 is 1: %0d %0d", b, d);
      '{.a, .b, .d}    : $display("%0d %0d %0d", a, b, d);
    endcase
  endtask

  initial begin
    s = '{5'd1, 5'd2, 5'd0};
    show;
    s = '{5'd1, 5'd2, 5'd3};
    show;
    s = '{5'd4, 5'd5, 5'd6};
    show;
  end
endmodule
