// 7.12.2, 11.4.4: with NaN among the elements or keys all are kept and the numbers are in
// order. Where NaN lands is open, so it is not printed.
module top;
  real kinds[5] = '{2.5, 0.0, -1.5, 0.25, 7.0};
  real q[$];
  real keys[$];
  int ids[$];
  function automatic void check(string label, real v[$], bit down);
    int n[5];
    real prev;
    bit seen;
    bit kept = 1;
    bit ordered = 1;
    foreach (v[i]) begin
      if (v[i] != v[i]) n[1]++;
      else begin
        foreach (kinds[k]) if (v[i] == kinds[k]) n[k]++;
        if (seen && (down ? v[i] > prev : v[i] < prev)) ordered = 0;
        prev = v[i];
        seen = 1;
      end
    end
    foreach (n[k]) if (n[k] != 50) kept = 0;
    $display("%s: size %0d kept %0d ordered %0d", label, v.size(), kept, ordered);
  endfunction
  initial begin
    kinds[1] = $bitstoreal(64'h7ff8_0000_0000_0000);
    for (int i = 0; i < 250; i++) begin
      q.push_back(kinds[i % 5]);
      ids.push_back(i);
    end
    q.sort();
    check("sort", q, 0);
    q.rsort();
    check("rsort", q, 1);
    ids.sort() with (kinds[item % 5]);
    foreach (ids[i]) keys.push_back(kinds[ids[i] % 5]);
    check("key", keys, 0);
  end
endmodule
