// 13.5.2: a member of an unpacked structure can be passed by reference, also
// one of an array element.
module t;
  typedef struct {
    int a;
    int b;
  } st;
  st s;
  st arr[3];

  task automatic update(ref int r);
    r = r + 10;
    $display("%0d %0d %0d", s.a, s.b, arr[1].b);
  endtask

  initial begin
    s.a = 1;
    s.b = 2;
    arr[1].a = 3;
    arr[1].b = 4;
    update(s.b);
    update(arr[1].b);
    $display("%0d %0d %0d", arr[0].b, arr[1].a, arr[2].a);
  end
endmodule
