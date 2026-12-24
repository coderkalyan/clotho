// 8.25, 8.16: at run time too, an object of one specialization is not of another.
class Base;
endclass

class D #(type T = int) extends Base;
endclass

module t;
  Base b;
  D #(int) di;
  D #(byte) db;
  int ok;
  initial begin
    di = new;
    b = di;
    ok = $cast(db, b);
    $display("to byte %0d", ok);
    ok = $cast(di, b);
    $display("to int %0d", ok);
  end
endmodule
