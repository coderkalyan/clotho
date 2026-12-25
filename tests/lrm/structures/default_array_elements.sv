// 7.2.2, Table 6-7: every element of an array of structures gets the default
// member values, and elsewhere the default value of the member's type.
module t;
  typedef struct {
    int         a = 5;
    int         b;
    logic [3:0] c;
  } st;
  st arr[3];

  initial
    for (int i = 0; i < 3; i++)
      $display("element %0d: %0d %0d %b", i, arr[i].a, arr[i].b, arr[i].c);
endmodule
