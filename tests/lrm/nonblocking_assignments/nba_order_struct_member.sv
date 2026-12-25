// 4.6 b), 10.4.2, 9.4.5: updates of a structure member and of a variable have one order.
module top;
  typedef struct {
    logic f;
    int n;
  } rec_t;

  rec_t s = '{0, 0};
  logic a = 0;
  int x = 0, y = 0;

  initial begin
    x <= @(posedge s.f) 1;
    x <= @(posedge a) 2;
    #1 s.f <= 1;
    a <= 1;
    #1 $display("member, variable %0d", x);

    s.f = 0;
    a = 0;
    y <= @(posedge a) 1;
    y <= @(posedge s.f) 2;
    #1 a <= 1;
    s.f <= 1;
    #1 $display("variable, member %0d", y);
  end
endmodule
