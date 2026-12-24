// 8.7, 8.9, 6.8: initializers of properties that are not integers, static and
// per object.
class C;
  typedef struct { int a; string b; } pair_t;
  static int arr[4] = '{1, 2, 3, 4};
  static string s = "text";
  static pair_t st = '{5, "five"};
  static int q[$] = '{6, 7};
  static int d[] = '{8, 9, 10};
  static C inst = new;
  string own_s = "own";
  real own_r = 1.5;
  pair_t own_st = '{11, "eleven"};
  int own_q[$] = '{1, 2};
endclass

module top;
  C a, b;
  initial begin
    $display("static array %0d %0d", C::arr[0], C::arr[3]);
    $display("static string %s", C::s);
    $display("static structure %0d %s", C::st.a, C::st.b);
    $display("static queue %0d %0d", C::q.size(), C::q[1]);
    $display("static dynamic array %0d %0d", C::d.size(), C::d[2]);
    $display("static object %0d", C::inst != null);
    a = new;
    b = new;
    $display("string %s", a.own_s);
    $display("real %0d", a.own_r == 1.5);
    $display("structure %0d %s", a.own_st.a, a.own_st.b);
    a.own_q.push_back(3);
    $display("queue %0d %0d", a.own_q.size(), b.own_q.size());
  end
endmodule
