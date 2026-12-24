// 15.4.9, G.4, 8.25, a ruling: a parameterized mailbox can have an unpacked
// structure or array as its message type. The message is a copy, so a later
// change of the variable does not reach it (13.5.1).
module top;
  typedef struct {
    int a;
    string s;
  } record_t;
  typedef int triple_t [3];
  typedef int list_t [$];

  mailbox #(record_t) records = new;
  mailbox #(triple_t) triples = new;
  mailbox #(list_t) lists = new;
  record_t r, r2;
  triple_t t, t2;
  list_t q, q2;

  initial begin
    r.a = 1;
    r.s = "text";
    records.put(r);
    r.a = 9;
    records.get(r2);
    $display("structure: %0d %s", r2.a, r2.s);

    foreach (t[i]) t[i] = i + 4;
    triples.put(t);
    t[1] = 9;
    triples.get(t2);
    $display("array: %0d %0d %0d", t2[0], t2[1], t2[2]);

    q.push_back(7);
    q.push_back(8);
    lists.put(q);
    q.push_back(9);
    lists.get(q2);
    $display("queue: size %0d, %0d %0d", q2.size(), q2[0], q2[1]);
  end
endmodule
