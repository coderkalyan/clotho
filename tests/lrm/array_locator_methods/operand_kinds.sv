// The array can be a structure member, a class property or an element of a queue (7.12).
class Store;
  int q[$];
endclass

module top;
  typedef int list_t[$];
  typedef struct {
    int id;
    int q[$];
  } holder_t;
  holder_t s;
  Store h;
  list_t qq[$] = '{'{1}, '{6, 7, 8, 9}};
  int n = 1;
  initial begin
    s.q = '{1, 6};
    h = new;
    h.q = '{7, 8, 2};
    $display("member %0d", s.q.find(x) with (x > 5).size());
    $display("property %0d", h.q.find(x) with (x > 5).size());
    $display("element %0d", qq[n].find(x) with (x > 5).size());
  end
endmodule
