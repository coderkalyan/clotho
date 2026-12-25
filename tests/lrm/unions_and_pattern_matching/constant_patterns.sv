module test;
  typedef enum { RED, GREEN, BLUE } color_t;
  typedef union tagged packed { int Num; color_t Col; } u_t;
  localparam int P = 4;
  u_t v;

  task show;
    case (v) matches
      tagged Num -5    : $display("negative");
      tagged Num P     : $display("parameter");
      tagged Num P + 1 : $display("expression");
      tagged Num .*    : $display("other number");
      tagged Col GREEN : $display("green");
      tagged Col .*    : $display("other color");
    endcase
  endtask

  initial begin
    v = tagged Num (-5);
    show;
    v = tagged Num 4;
    show;
    v = tagged Num 5;
    show;
    v = tagged Num 1;
    show;
    v = tagged Col GREEN;
    show;
    v = tagged Col BLUE;
    show;
  end
endmodule
