// 7.8.5: the order of indices without a relational operator is arbitrary, but it
// stays the same while no index is added or deleted, even if elements change.
module top;
  typedef struct {
    string name;
    int id;
  } key_t;
  int a[key_t];
  key_t k;
  int sum;
  string order1[$], order2[$];
  initial begin
    k = '{"a", 1};
    a[k] = 1;
    k = '{"a", 2};
    a[k] = 2;
    k = '{"b", 1};
    a[k] = 4;
    if (a.first(k))
      do begin
        order1.push_back($sformatf("%s%0d", k.name, k.id));
        sum += a[k];
      end while (a.next(k));
    $display("visits %0d sum %0d", order1.size(), sum);
    k = '{"a", 2};
    a[k] = 100;
    if (a.first(k))
      do order2.push_back($sformatf("%s%0d", k.name, k.id)); while (a.next(k));
    $display("same order %0d", order1 == order2);
  end
endmodule
