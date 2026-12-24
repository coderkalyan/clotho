// 4.6 b), 10.4.2: execution order holds between a whole aggregate and its parts,
// between a concatenation and its items, and for a variable that is not a vector.
module top;
  typedef struct {
    int n;
    string name;
    real r;
  } rec_t;

  int arr1 [0:2];
  int arr2 [0:2];
  rec_t src, s1, s2;
  logic [3:0] x1, y1, x2, y2;
  real r;

  initial begin
    src.n = 1;
    src.name = "one";
    src.r = 1.5;

    arr1 <= '{1, 2, 3};
    arr1[1] <= 9;
    arr2[1] <= 9;
    arr2 <= '{1, 2, 3};

    s1 <= src;
    s1.name <= "member";
    s2.name <= "member";
    s2 <= src;

    {x1, y1} <= 8'h12;
    x1 <= 4'h7;
    x2 <= 4'h7;
    {x2, y2} <= 8'h12;

    r <= 1.5;
    r <= 2.5;

    #1;
    $display("array, element: %0d %0d %0d", arr1[0], arr1[1], arr1[2]);
    $display("element, array: %0d %0d %0d", arr2[0], arr2[1], arr2[2]);
    $display("struct, member: %0d %s %0.1f", s1.n, s1.name, s1.r);
    $display("member, struct: %0d %s %0.1f", s2.n, s2.name, s2.r);
    $display("concatenation, item: %h %h", x1, y1);
    $display("item, concatenation: %h %h", x2, y2);
    $display("real: %0.1f", r);
  end
endmodule
