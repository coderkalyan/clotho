// 20.6.1 a, f, h: the example of the clause.
typedef bit node;

module top;
  typedef struct {node A,B;} AB_t;
  AB_t one;
  AB_t AB[10];
  initial begin
    $display("%s", $typename(one));
    $display("%s", $typename(AB));
  end
endmodule
