// 23.7: a dotted name whose first part is a data object is a member select, even
// if an instance of the same name exists further out.
module sub;
  int a;
endmodule

module t;
  typedef struct {
    int a;
  } st;
  sub u ();

  initial begin
    u.a = 1;
    begin : inner
      automatic st u;
      u.a = 2;
      $display("%0d", u.a);
    end
    $display("%0d", u.a);
  end
endmodule
