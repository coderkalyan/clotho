// Variables of types other than vectors are legal targets.
module top;
  typedef enum {RED, GREEN, BLUE} color_t;
  typedef struct {
    logic [3:0] x;
    logic [3:0] y;
  } pair_t;
  real ri, r;
  string si, s;
  color_t ei, e;
  logic [3:0] a, b;
  pair_t p;
  assign r = 2.0 * ri;
  assign s = si;
  assign e = ei;
  assign p = '{a, b};

  task show;
    $display("real    %0.2f", r);
    $display("string  %s", s);
    $display("enum    %0d", e);
    $display("struct  %0d %0d", p.x, p.y);
  endtask

  initial begin
    ri = 1.5; si = "one"; ei = GREEN; a = 4'd1; b = 4'd2;
    #1 show;
    ri = 0.25; si = "three"; ei = BLUE; b = 4'd7;
    #1 show;
  end
endmodule
