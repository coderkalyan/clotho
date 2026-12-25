module test;
  typedef struct packed { bit [4:0] reg1, reg2, regd; } add_t;
  add_t s;

  task show;
    case (s) matches
      '{regd:5'd3}                      : $display("regd is 3");
      '{regd:.d, reg1:.a} &&& a == 5'd4 : $display("reg1 is 4: %0d %0d", a, d);
      '{reg2:.b, regd:.d, reg1:.a}      : $display("%0d %0d %0d", a, b, d);
    endcase
  endtask

  initial begin
    s = '{5'd1, 5'd2, 5'd3};
    show;
    s = '{5'd4, 5'd5, 5'd6};
    show;
    s = '{5'd7, 5'd8, 5'd9};
    show;
  end
endmodule
